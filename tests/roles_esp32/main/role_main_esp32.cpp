/*
 * ESP32 WROOM build of the role test: the scenario code is shared with ../roles.
 * The board MAC does not match AP/STA/PLAIN, so it runs as an extra plain node
 * (the "PLAIN" branch of runPlain()).
 */
#include "../../roles/main/role_main.cpp"
