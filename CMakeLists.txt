cmake_minimum_required(VERSION 3.16)

# Standalone ESP_NOW project: flashed directly through its own main/.
# The library is components/espnow/ (the same one other firmwares use).
#
# The ed25519 component is NOT referenced by a local path: the IDF component
# manager pulls it from GitHub according to main/idf_component.yml.
#
# The keys are never in git. The ed25519 component requires them INSIDE this
# project, at a fixed relative place — no path is hardcoded here:
#
#   certs/mfr_pk.pem           manufacturer PUBLIC key
#   certs/device_signature.h   this board's signature
#
# If either is missing the build stops and names the exact path.

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ESP_NOW)
