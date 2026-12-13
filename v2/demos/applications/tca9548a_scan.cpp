// Copyright 2026 Khalil Estell and the libhal contributors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

module expander_demos;

import std;

import hal;
import hal.util;
import hal.expander;

// Lists the devices found on each of the mux's eight downstream buses, once a
// second.
void application()
{
  using namespace std::chrono_literals;

  auto console = resources::console();
  auto i2c = resources::i2c();

  hal::write(*console, "[tca9548a] I2C scanner starting\n");

  hal::no_op_lock lock;  // everything runs in one context
  hal::expander::tca9548a mux(i2c, lock);

  while (true) {
    for (hal::byte port = 0; port < 8; port++) {
      // An adapter selects its port before each transaction it forwards.
      hal::expander::tca9548a::i2c bus(mux, static_cast<hal::byte>(1U << port));

      hal::print<32>(
        *console, "\nDevices found on port %u:", static_cast<unsigned>(port));
      // 0x00-0x07 and 0x78-0x7F are reserved addresses.
      for (hal::byte address = 0x08; address < 0x78; address++) {
        if (hal::probe(bus, address)) {
          hal::print<8>(*console, " 0x%02X", static_cast<unsigned>(address));
        }
      }
    }
    hal::write(*console, "\n");
    hal::sleep_for(1s);
  }
}
