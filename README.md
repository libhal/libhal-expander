# libhal-expander

[![✅ Checks](https://github.com/libhal/libhal-expander/actions/workflows/ci.yml/badge.svg)](https://github.com/libhal/libhal-expander/actions/workflows/ci.yml)
[![GitHub stars](https://img.shields.io/github/stars/libhal/libhal-expander.svg)](https://github.com/libhal/libhal-expander/stargazers)
[![GitHub forks](https://img.shields.io/github/forks/libhal/libhal-expander.svg)](https://github.com/libhal/libhal-expander/network)
[![GitHub issues](https://img.shields.io/github/issues/libhal/libhal-expander.svg)](https://github.com/libhal/libhal-expander/issues)

libhal compatible device drivers IO expander type devices.

## 🗂️ Versions

This repository holds one directory per major version:

| Directory | Package version  | Requires |
| --------- | ---------------- | -------- |
| `v1/`     | `1.x.y`          | libhal 4 |
| `v2/`     | `2.0.0-alpha.N`  | libhal 5 |

Each directory is built, tested and released on its own. `v2/` is being ported
from `v1/` one driver at a time and is released as alphas until every driver
is ported. The commands below are for `v1/`, except in
[🧪 v2 status](#-v2-status).

## 🧪 v2 status

These drivers are ported to `v2/`:

| Driver   | Interfaces                                        |
| -------- | ------------------------------------------------- |
| PCA9685  | `hal::pwm16`                                      |
| TCA9548A | `hal::i2c`                                        |
| TLA2528  | `hal::adc16`, `hal::input_pin`, `hal::output_pin` |

> [!WARNING]
> The `v2/` drivers have been ported but not yet tested on hardware. They pass
> their unit tests and their demos build, but nobody has run them on a real
> chip yet. If you try one, please open an issue with what you find.

The `v2/` demos are in [`v2/demos/applications`](v2/demos/applications). They
run on the `stm32f103c8`. To build them, create the package as `latest` for
that chip, then build the demos:

```bash
conan create v2 --version=latest -pr:a hal/tc/llvm-23 -pr:h hal/mcu/stm32f103c8 --build=missing
conan build v2/demos -pr:a hal/tc/llvm-23 -pr:h hal/mcu/stm32f103c8 --build=missing
```

## 📚 Software APIs & Usage

To learn about the available drivers and APIs see the the headers in the
[`v1/include/libhal-expander`](https://github.com/libhal/libhal-expander/tree/main/v1/include/libhal-expander)
directory.

## 🧰 Getting Started with libhal

Checkout the
[🚀 Getting Started](https://libhal.github.io/getting_started/)
instructions.

## 📦 Building & installing the Library Package

To build and install the package, start at the root of the repo and execute the
following command:

```bash
conan create v1 -pr hal/tc/llvm -pr hal/mcu/stm32f103c8
```

To compile the package for the `lpc4078`, simply replace the `stm32f103c8`
profile with the appropriate profile name. For example:

```bash
conan create v1 -pr hal/tc/llvm -pr hal/mcu/lpc4078
```

To build for you local machine, simply supply the OS

```bash
conan create v1 -pr hal/tc/llvm -pr hal/os/mac
conan create v1 -pr hal/tc/llvm -pr hal/os/linux
conan create v1 -pr hal/tc/llvm -pr hal/os/windows
```

## 🏗️ Building Demos

In order to build the demos you must have created `latest` version of the
package. If you haven't done so, see:
[📦 Building & installing the Library Package](#-building--installing-the-library-package).

To build demos, start at the root of the repo and execute the following command:

```bash
conan build v1/demos -pr hal/tc/llvm -pr hal/mcu/stm32f103c8
```

Replace `hal/mcu/stm32f103c8` with:

- `hal/mcu/lcp4078`
- `hal/bare/mod-lpc40-v5`
- `hal/bare/mod-stm32f1-v5`

Demos are only supported by the platforms listed in the `v1/demos/platforms/`
directory.

## 📋 Adding `libhal-expander` to your project

Add the following to your `requirements()` method within your application or
library's `conanfile.py`:

```python
    def requirements(self):
        self.requires("libhal-expander/[^1.0.0]")
```

Replace version `1.0.0` with the desired version of the library.

Assuming you are using CMake, you'll need to find and link the package to your
executable:

```cmake
find_package(libhal-expander REQUIRED CONFIG)
target_link_libraries(app.elf PRIVATE libhal::expander)
```

Replace `app.elf` with the name of your executable.

The available headers for your app or library will exist in the
[`v1/include/libhal-expander/`](./v1/include/libhal-expander) directory.

## 🌟 Package Semantic Versioning Explained

In libhal, different libraries have different requirements and expectations for
how their libraries will be used and how to interpret changes in the semantic
version of a library.

If you are not familiar with [SEMVER](https://semver.org/) you can click the
link to learn more.

### 💥 Major changes

The major number will increment in the event of:

1. An API break
2. A behavior change

We define an API break as an intentional change to the public interface, found
within the `include/` directory, that removes or changes an API in such a way
that code that previously built would no longer be capable of building.

We define a "behavior change" as an intentional change to the documentation of
a public API that would change the API's behavior such that previous and later
versions of the same API would do observably different things.

The usage of the term "intentional" means that the break or behavior change was
expected and accepted for a release. If an API break occurs on accident when it
wasn't previously desired, then such a change should be rolled back and an
alternative non-API breaking solution should be found.

You can depend on the major number to provide API and behavioral
stability for your application. If you upgrade to a new major numbered version
of libhal, your code and applications may or may not continue to work as
expected or compile. Because of this, we try our best to not update the
major number.

### 🚀 Minor changes

The minor number will increment if a new interface, API, or type is introduced
into the public interface.

### 🐞 Patch Changes

The patch number will increment if:

1. Bug fixes that align code to the behavior of an API, improves performance
   or improves code size efficiency.
2. Any changes occur within the `/include/libhal-expander/experimental`
   directory.
3. An ABI break

For now, you cannot expect ABI or API stability with anything in the
`/include/libhal-expander/experimental` directory.

ABI breaks with board libraries used directly in applications do cause no issue
and thus are allowed to be patch changes.

## Contributing

See [`CONTRIBUTING.md`](https://github.com/libhal/.github/blob/main/CONTRIBUTING.md) for details.

## License

Apache 2.0; see [`LICENSE`](LICENSE) for details.
