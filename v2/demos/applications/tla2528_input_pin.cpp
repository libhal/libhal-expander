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

module;

#include <cstdio>

module expander_demos;

import std;

import hal;
import hal.util;
import hal.expander;

// Prints the level of each of the eight pins as digital inputs, twice a
// second. The chip has no pull resistors, so give each pin an external one.
void application()
{
  using namespace std::chrono_literals;

  auto i2c = resources::i2c();

  std::printf("[tla2528] input pin demo starting\n");

  hal::no_op_lock lock;  // everything runs in one context
  hal::expander::tla2528 chip(i2c, lock);
  // The pin objects can't be moved, so they are built in place.
  hal::expander::tla2528::input_pin pin0(chip, 0);
  hal::expander::tla2528::input_pin pin1(chip, 1);
  hal::expander::tla2528::input_pin pin2(chip, 2);
  hal::expander::tla2528::input_pin pin3(chip, 3);
  hal::expander::tla2528::input_pin pin4(chip, 4);
  hal::expander::tla2528::input_pin pin5(chip, 5);
  hal::expander::tla2528::input_pin pin6(chip, 6);
  hal::expander::tla2528::input_pin pin7(chip, 7);
  std::array<hal::input_pin*, 8> const pins{ &pin0, &pin1, &pin2, &pin3,
                                             &pin4, &pin5, &pin6, &pin7 };

  while (true) {
    // fputs(), since a printf() of text without a '\n' links all of printf
    std::fputs("levels (pin 0 first): ", stdout);
    for (auto* pin : pins) {
      std::putchar(pin->level() ? '1' : '0');
    }
    std::putchar('\n');
    hal::sleep_for(500ms);
  }
}
