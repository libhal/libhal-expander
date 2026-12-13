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

// Prints a sample from each of the eight pins as an ADC, twice a second.
void application()
{
  using namespace std::chrono_literals;

  auto console = resources::console();
  auto i2c = resources::i2c();

  hal::write(*console, "[tla2528] ADC demo starting\n");

  hal::no_op_lock lock;  // everything runs in one context
  hal::expander::tla2528 chip(i2c, lock);
  // The pins' adc objects can't be moved, so they are built in place.
  hal::expander::tla2528::adc adc0(chip, 0);
  hal::expander::tla2528::adc adc1(chip, 1);
  hal::expander::tla2528::adc adc2(chip, 2);
  hal::expander::tla2528::adc adc3(chip, 3);
  hal::expander::tla2528::adc adc4(chip, 4);
  hal::expander::tla2528::adc adc5(chip, 5);
  hal::expander::tla2528::adc adc6(chip, 6);
  hal::expander::tla2528::adc adc7(chip, 7);
  std::array<hal::adc16*, 8> const adcs{ &adc0, &adc1, &adc2, &adc3,
                                         &adc4, &adc5, &adc6, &adc7 };

  while (true) {
    hal::write(*console, "\nvalues:\n");
    for (std::size_t pin = 0; pin < adcs.size(); pin++) {
      hal::print<32>(*console,
                     "%u: 0x%04X\n",
                     static_cast<unsigned>(pin),
                     static_cast<unsigned>(adcs[pin]->read()));
    }
    hal::sleep_for(500ms);
  }
}
