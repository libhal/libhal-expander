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

// Counts up in binary on the eight pins as digital outputs, pin 0 being the
// lowest bit, five steps a second. Set open_drain to true to try the
// open-drain mode, which needs a pull-up resistor on each pin.
void application()
{
  using namespace std::chrono_literals;
  constexpr hal::pin_settings settings{ .resistor = hal::pin_resistor::none,
                                        .open_drain = false };

  auto console = resources::console();
  auto i2c = resources::i2c();

  hal::write(*console, "[tla2528] output pin demo: counting in binary\n");

  hal::no_op_lock lock;  // everything runs in one context
  hal::expander::tla2528 chip(i2c, lock);
  // The pin objects can't be moved, so they are built in place.
  hal::expander::tla2528::output_pin pin0(chip, 0, settings);
  hal::expander::tla2528::output_pin pin1(chip, 1, settings);
  hal::expander::tla2528::output_pin pin2(chip, 2, settings);
  hal::expander::tla2528::output_pin pin3(chip, 3, settings);
  hal::expander::tla2528::output_pin pin4(chip, 4, settings);
  hal::expander::tla2528::output_pin pin5(chip, 5, settings);
  hal::expander::tla2528::output_pin pin6(chip, 6, settings);
  hal::expander::tla2528::output_pin pin7(chip, 7, settings);
  std::array<hal::output_pin*, 8> const pins{ &pin0, &pin1, &pin2, &pin3,
                                              &pin4, &pin5, &pin6, &pin7 };

  hal::byte count = 0;
  while (true) {
    count++;
    for (std::size_t bit = 0; bit < pins.size(); bit++) {
      pins[bit]->level(((count >> bit) & 1U) != 0);
    }
    hal::print<16>(*console, "count: 0x%02X\n", static_cast<unsigned>(count));
    hal::sleep_for(200ms);
  }
}
