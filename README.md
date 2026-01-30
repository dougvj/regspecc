# regspecc

A code generator that converts YAML hardware register specifications into C header files with enums, bit masks, and helper macros.

## Overview

When working with hardware registers, you typically need offset constants, field masks, bit shift values, and named values for each register. Maintaining these by hand is tedious and error-prone. regspecc lets you define registers in YAML and generates correct C headers automatically.

## Building

Requires a C99 compiler and libyaml:

```sh
make
```

The output binary is `build/regspecc`.

## Usage

```sh
./build/regspecc input.yaml output.h
```

## YAML Spec Format

A spec file contains one or more register maps. Each map has a name and a list of registers. Each register has fields with bit offsets, widths, and optional named values.

```yaml
- name: My Device
  description: Example device registers
  regs:
    - name: Control
      description: Main control register
      bit_width: 32
      byte_offset: 0x00
      type: rw
      fields:
        - name: enable
          description: Enable the device
          bit_offset: 0
          bit_width: 1
        - name: mode
          description: Operating mode
          bit_offset: 1
          bit_width: 2
          named_values:
            - name: idle
              value: 0
            - name: active
              value: 1
            - name: sleep
              value: 2
    - name: Status
      description: Device status
      bit_width: 32
      byte_offset: 0x04
      type: r
      fields:
        - name: ready
          bit_offset: 0
          bit_width: 1
```

## Generated Output

For the above spec, regspecc generates:

- **Register offset enums**: `MY_DEVICE_CONTROL = 0x00000000`, `MY_DEVICE_STATUS = 0x00000004`
- **Field mask enums**: `MY_DEVICE_CONTROL_ENABLE = 0x00000001`, `MY_DEVICE_CONTROL_MODE = 0x00000006`
- **Field offset enums**: `MY_DEVICE_CONTROL_ENABLE_OFFSET = 0`, `MY_DEVICE_CONTROL_MODE_OFFSET = 1`
- **Named value enums**: `MY_DEVICE_CONTROL_MODE_IDLE = 0`, `MY_DEVICE_CONTROL_MODE_ACTIVE = 1`
- **Helper macros**:

```c
// Set a field value in a register
REG_SET_FIELD(reg, MY_DEVICE_CONTROL_MODE, MY_DEVICE_CONTROL_MODE_ACTIVE);

// Read a field value from a register
int mode = REG_GET_FIELD(reg, MY_DEVICE_CONTROL_MODE);
```

## Validation

The tool validates specs before generating code:

- Registers must have name, bit_width, and byte_offset
- Fields must have name, bit_offset, and bit_width
- Overlapping registers are detected (read-only/write-only overlap is allowed)
- Overlapping fields within a register are detected
- Field values are checked against register/field capacity

## Register Types

- `r` - Read only
- `w` - Write only
- `rw` - Read/Write (default)

## Supported Register Widths

8, 16, 32, and 64 bit registers are supported.
