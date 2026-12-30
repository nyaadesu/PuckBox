#!/usr/bin/env bash
# Makes the signing key for updates. Run once, on your own computer. The private key stays in KEY (back it up);
# only the public half is written into the repository.
set -euo pipefail
key=${1:-${PUCKBOX_KEY:-$HOME/.config/puckbox/update_key.pem}}
header=$(dirname "$0")/../config/update_key.hpp
if [[ ! -f $key ]]; then
  mkdir -p "$(dirname "$key")"
  (umask 077 && openssl ecparam -name prime256v1 -genkey -noout -out "$key")
  echo "New private key: $key"
fi
# KEY may also be the public half alone, when the private one is kept elsewhere.
half=()
grep -q 'BEGIN PUBLIC KEY' "$key" && half=(-pubin)
public=$(openssl ec "${half[@]}" -in "$key" -pubout -outform DER 2>/dev/null | tail -c 65 | od -An -v -tx1 | tr -d ' \n')
[[ ${#public} == 130 ]] || { echo "Could not read $key" >&2; exit 1; }
bytes=$(sed 's/../0x&, /g; s/, $//' <<<"$public" | fold -w 96 | sed 's/^ */    /; s/ *$//')
awk -v bytes="$bytes" '
  /UPDATE_KEY\[65\]/ { print "inline constexpr uint8_t UPDATE_KEY[65] = {"; print bytes; print "};"
                      if ($0 !~ /};/) skip = 1; next }
  skip { if ($0 ~ /^};/) skip = 0; next }
  { print }' "$header" >"$header.new"
mv "$header.new" "$header"
echo "Public key written to config/update_key.hpp. Commit it, build, and flash once over the cable."
