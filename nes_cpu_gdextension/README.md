# NESCPU GDExtension

Drop this folder into the Godot project so `nes_cpu.gdextension` is imported. The node type is `NESCPU`. Keep a child node named `PPU` with the same script API the original CPU called:

- signal `nmi_requested`
- `cpu_read_register(address)` / `cpu_write_register(address, value)`
- `clock(ppu_cycles)`
- properties `oam`, `oam_address`, `pattern_ram`

`load_ines_rom(path)` still accepts mapper 0 only, mirrors 16 KB PRG, and writes CHR into `PPU.pattern_ram`.

A `.gdextension` file cannot contain C++. Godot loads the shared library named in `nes_cpu.gdextension`. Compile `src/nes_cpu.cpp` and `src/register_types.cpp` against godot-cpp for Godot 4.2+, with entry symbol `nes_cpu_library_init`, and put the binary in `bin/` using the filename for your platform. No SCons, CMake, or Python project is included.
