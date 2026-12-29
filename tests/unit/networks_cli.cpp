// Runs one command per line, with tabs between its fields, on the networks of a device.
#include <iostream>
#include <string>
#include <vector>

#include "networks.h"
#include "wifi_change.h"

using namespace esphome::setup_wifi;

static Network named(const std::string &ssid, const std::string &password) {
  Network network{};
  ssid.copy(network.ssid, sizeof(network.ssid) - 1);
  password.copy(network.password, sizeof(network.password) - 1);
  return network;
}

int main() {
  DeviceNetworks device;
  TypedTrial trial;
  WifiChange change;
  std::string line;
  while (std::getline(std::cin, line)) {
    std::vector<std::string> field;
    for (size_t start = 0, end = 0; end != std::string::npos; start = end + 1) {
      end = line.find('\t', start);
      field.push_back(line.substr(start, end - start));
    }
    auto number = [&field](size_t i) { return static_cast<uint32_t>(std::stoul(field[i])); };
    const std::string &command = field[0];
    if (command == "compiled") {
      device.compiled.push_back(named(field[1], field[2]));
    } else if (command == "current") {
      device.current = named(field[1], field[2]);
    } else if (command == "list") {
      std::vector<Network> list;
      bool valid = true;
      for (size_t i = 1; i + 1 < field.size(); i += 2)
        valid = valid && add_saved(list, field[i], field[i + 1]);
      if (valid)
        device.saved = list;
      std::cout << (valid ? "taken" : "ignored") << "\n";
    } else if (command == "typed" || command == "joined" || command == "reached") {
      const bool changed = device.joined(named(field[1], field[2]), command == "typed", command == "reached");
      std::cout << (changed ? "changed" : "same") << "\n";
    } else if (command == "order") {
      for (const RankedNetwork &item : device.in_order(number(1)))
        std::cout << item.network.ssid << ":" << item.network.password << ":" << static_cast<int>(item.rank) << " ";
      std::cout << (device.takes_turns() ? "turns" : "no turns") << "\n";
    } else if (command == "record") {
      const StoredList list{number(1), number(2), number(3), {}};
      std::cout << (list.is_for(number(4)) ? "counts" : "forgotten") << "\n";
    } else if (command == "trial") {
      std::cout << (trial.is_over(named(field[1], field[2]), number(3)) ? "over" : "trying") << "\n";
    } else if (command == "restore") {
      std::cout << (change.restore({number(1), number(2)}) ? "interrupted " : "known ") << change.report() << "\n";
    } else if (command == "ask") {
      static const char *const ANSWERS[] = {"ignored", "repeated", "refused", "started"};
      const ChangeAnswer answer = change.ask(number(1), field[2] == "possible", number(3));
      std::cout << ANSWERS[static_cast<int>(answer)] << " " << change.report() << "\n";
    } else if (command == "step") {
      const bool joined = line.find("joined") != std::string::npos;
      const bool online = line.find("online") != std::string::npos;
      const bool reconnected = line.find("reconnected") != std::string::npos;
      change.step(joined, online || reconnected, reconnected, number(1));
      std::cout << (change.running() ? "running " : "idle ") << change.report() << "\n";
    } else {
      return 1;
    }
  }
}
