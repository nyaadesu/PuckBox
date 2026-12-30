#include "updater.hpp"

#include <algorithm>
#include <cstring>

#include "esp_ota_ops.h"
#include "psa/crypto.h"

#include "event_log.hpp"
#include "update_key.hpp"

using namespace puckbox;

static const esp_partition_t *slot;
static esp_ota_handle_t ota;
static psa_hash_operation_t hash;
static uint8_t wanted_signature[UPDATE_SIGNATURE];
static uint32_t total, received;
static bool running;

bool update_running() { return running; }

void update_abort()
{
    if (!running)
        return;
    running = false;
    esp_ota_abort(ota);
    psa_hash_abort(&hash);
    log_event("update: stopped at %u of %u bytes", static_cast<unsigned>(received), static_cast<unsigned>(total));
}

static const char *fail(const char *why)
{
    log_event("update: %s", why);
    update_abort();
    return why;
}

const char *update_begin(uint32_t size, const uint8_t (&signature)[UPDATE_SIGNATURE])
{
    update_abort();
    if (UPDATE_KEY[0] != 0x04)
        return fail("this firmware has no update key; flash one that has over the cable");
    slot = esp_ota_get_next_update_partition(nullptr);
    if (!slot || !size || size > slot->size)
        return fail("the file does not fit");
    hash = PSA_HASH_OPERATION_INIT;
    if (psa_crypto_init() != PSA_SUCCESS || psa_hash_setup(&hash, PSA_ALG_SHA_256) != PSA_SUCCESS)
        return fail("cannot check signatures");
    // Erasing as it goes, so that the start does not hold Bluetooth up.
    if (esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK) {
        psa_hash_abort(&hash);
        return fail("could not start writing");
    }
    std::memcpy(wanted_signature, signature, sizeof wanted_signature);
    total = size, received = 0;
    running = true;
    log_event("update: %u bytes into %s", static_cast<unsigned>(size), slot->label);
    return nullptr;
}

const char *update_data(const uint8_t *data, size_t size)
{
    if (!running)
        return "no update under way";
    if (size > total - received)
        return fail("more data than announced");
    if (esp_ota_write(ota, data, size) != ESP_OK || psa_hash_update(&hash, data, size) != PSA_SUCCESS)
        return fail("could not write it");
    received += size;
    return nullptr;
}

static bool signature_good()
{
    uint8_t digest[32];
    size_t length = 0;
    if (psa_hash_finish(&hash, digest, sizeof digest, &length) != PSA_SUCCESS)
        return false;
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_VERIFY_HASH);
    psa_set_key_algorithm(&attributes, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    psa_set_key_type(&attributes, PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attributes, 256);
    psa_key_id_t key = 0;
    if (psa_import_key(&attributes, UPDATE_KEY, sizeof UPDATE_KEY, &key) != PSA_SUCCESS)
        return false;
    const bool good = psa_verify_hash(key, PSA_ALG_ECDSA(PSA_ALG_SHA_256), digest, length, wanted_signature,
                                      sizeof wanted_signature) == PSA_SUCCESS;
    psa_destroy_key(key);
    return good;
}

const char *update_finish()
{
    if (!running)
        return "no update under way";
    if (received != total)
        return fail("part of the file is missing");
    if (!signature_good())
        return fail("the signature is not from your key");
    running = false;
    // esp_ota_end also checks that the image is whole and made for this chip.
    if (esp_ota_end(ota) != ESP_OK || esp_ota_set_boot_partition(slot) != ESP_OK)
        return fail("not a firmware this board can run");
    log_event("update: installed in %s, restarting", slot->label);
    return nullptr;
}
