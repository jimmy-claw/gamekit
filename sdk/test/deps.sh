# Sourced by test scripts: include/lib paths for nlohmann_json, libsodium and curl, from Nix
# (override with JSON_INCLUDE, SODIUM_INCLUDE, SODIUM_LIB, CURL_INCLUDE, CURL_LIB).
# The nixpkgs logos-module-builder 0.3.1 pins: the same libraries the modules ship with.
GK_NIXPKGS=${GK_NIXPKGS:-github:NixOS/nixpkgs/e9f00bd893984bc8ce46c895c3bf7cac95331127}
_gk_out() { nix build --no-link --print-out-paths "$GK_NIXPKGS#$1" 2>/dev/null | head -1; }
NJ=${JSON_INCLUDE:-$(_gk_out nlohmann_json)/include}
SI=${SODIUM_INCLUDE:-$(_gk_out libsodium.dev)/include}
SL=${SODIUM_LIB:-$(_gk_out libsodium.out)/lib}
CI=${CURL_INCLUDE:-$(_gk_out curl.dev)/include}
CL=${CURL_LIB:-$(_gk_out curl.out)/lib}
GK_SDK="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
