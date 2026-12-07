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

// Ramps all sixteen channels from 0% to 100% duty cycle together, in 5% steps,
// at 1 kHz.
void application()
{
  using namespace std::chrono_literals;
  using namespace mp_units::si::unit_symbols;

  auto console = resources::console();
  auto i2c = resources::i2c();

  hal::write(*console, "[pca9685] Application Starting...\n");

  hal::expander::pca9685 pca9685(i2c);
  pca9685.frequency(1 * kHz);

  std::array<hal::upercent16, hal::expander::pca9685::channel_count> duty{};
  while (true) {
    for (hal::u16 step = 0; step <= 20; step++) {
      // step out of 20: 0%, 5%, ... 100%
      duty.fill(hal::scale{ step, 20 });
      // One write sets every channel, so they all change in the same period.
      pca9685.channels().duty_cycles(duty);
      hal::sleep_for(50ms);
    }
  }
}
