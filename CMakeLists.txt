cmake_minimum_required(VERSION 3.16)

# Standalone ESP_NOW project: flashed directly through its own main/.
# The library is components/espnow/ (the same one other firmwares use).
#
# The ed25519 component is NOT referenced by a local path: the IDF component
# manager pulls it from GitHub according to main/idf_component.yml.
#
# The keys are never in git. The ed25519 component ships its own certs/ folder
# (with a README saying what goes there) and reads the keys from it, so there is
# no path to configure here:
#
#   managed_components/ed25519/certs/mfr_pk.pem
#   managed_components/ed25519/certs/device_signature.h
#
# If either is missing the build stops and names the exact path.

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ESP_NOW)
