// Puts each "name password" pair first in a list of three and prints the list after each one.
#include <cstdio>

#include "typed_networks.h"

struct Network {
  char ssid[33];
  char password[65];
};

int main() {
  esphome::setup_wifi::TypedNetworks<Network, 3> list{};
  Network typed{};
  while (scanf("%32s %64s", typed.ssid, typed.password) == 2) {
    printf("%s", list.put_first(typed) ? "changed" : "same");
    for (size_t i = 0; i < list.count; i++)
      printf(" %s:%s", list.networks[i].ssid, list.networks[i].password);
    printf("\n");
    typed = {};
  }
}
