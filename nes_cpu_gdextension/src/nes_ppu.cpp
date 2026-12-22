#include "nes_ppu.h"

#include "mapper.h" // Add at top of nes_ppu.cpp

#include <godot_cpp/core/class_db.hpp>

using namespace godot;

void NESPPU::set_mapper(Mapper *new_mapper) {
    mapper = new_mapper;
}

int NESPPU::get_pattern_byte(int address) const {
    address &= 0x1FFF;
    uint8_t mapped = 0;
    if (mapper != nullptr && mapper->ppu_read(address, mapped)) {
        return mapped;
    }
    return address < pattern_ram.size() ? static_cast<int>(pattern_ram[address]) : 0;
}




void NESPPU::_bind_methods() {
    ClassDB::bind_method(D_METHOD("clock", "ppu_cycles"), &NESPPU::clock);
    ClassDB::bind_method(D_METHOD("cpu_read_register", "register_address"), &NESPPU::cpu_read_register);
    ClassDB::bind_method(D_METHOD("cpu_write_register", "register_address", "value"), &NESPPU::cpu_write_register);
    ClassDB::bind_method(D_METHOD("ppu_read", "address"), &NESPPU::ppu_read);
    ClassDB::bind_method(D_METHOD("ppu_write", "address", "value"), &NESPPU::ppu_write);

#define BIND_INT_PROPERTY(name) \
    ClassDB::bind_method(D_METHOD("get_" #name), &NESPPU::get_##name); \
    ClassDB::bind_method(D_METHOD("set_" #name, "value"), &NESPPU::set_##name); \
    ADD_PROPERTY(PropertyInfo(Variant::INT, #name), "set_" #name, "get_" #name)

#define BIND_ARRAY_PROPERTY(name) \
    ClassDB::bind_method(D_METHOD("get_" #name), &NESPPU::get_##name); \
    ClassDB::bind_method(D_METHOD("set_" #name, "value"), &NESPPU::set_##name); \
    ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, #name), "set_" #name, "get_" #name)

    BIND_INT_PROPERTY(control);
    BIND_INT_PROPERTY(mask);
    BIND_INT_PROPERTY(status);
    BIND_INT_PROPERTY(oam_address);
    BIND_ARRAY_PROPERTY(pattern_ram);
    BIND_ARRAY_PROPERTY(nametable_ram);
    BIND_ARRAY_PROPERTY(palette_ram);
    BIND_ARRAY_PROPERTY(oam);
    BIND_INT_PROPERTY(vram_address);
    BIND_INT_PROPERTY(temporary_address);
    BIND_INT_PROPERTY(fine_x);
    BIND_INT_PROPERTY(scroll_x);
    BIND_INT_PROPERTY(scroll_y);

    ClassDB::bind_method(D_METHOD("get_write_toggle"), &NESPPU::get_write_toggle);
    ClassDB::bind_method(D_METHOD("set_write_toggle", "value"), &NESPPU::set_write_toggle);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "write_toggle"), "set_write_toggle", "get_write_toggle");

    BIND_INT_PROPERTY(read_buffer);
    BIND_INT_PROPERTY(open_bus);
    BIND_INT_PROPERTY(dot);
    BIND_INT_PROPERTY(scanline);
    BIND_INT_PROPERTY(frame);

    ADD_SIGNAL(MethodInfo("nmi_requested"));
    ADD_SIGNAL(MethodInfo("scanline_started",
    PropertyInfo(Variant::INT, "scanline")));
    
    ClassDB::bind_method(
        D_METHOD("test_mirroring"),
        &NESPPU::test_mirroring
    );

    ClassDB::bind_method(
        D_METHOD("set_mirroring", "value"),
        &NESPPU::set_mirroring
    );
   
    ClassDB::bind_method(
        D_METHOD("get_mirroring"),
        &NESPPU::get_mirroring
    );
   
    ClassDB::bind_method(
        D_METHOD("set_four_screen", "value"),
        &NESPPU::set_four_screen
    );
    
    ClassDB::bind_method(
        D_METHOD("get_four_screen"),
        &NESPPU::get_four_screen
    );
    
    ClassDB::bind_method(
        D_METHOD("get_scanline_scroll_x"),
        &NESPPU::get_scanline_scroll_x
    );
   
    ClassDB::bind_method(
        D_METHOD("get_scanline_scroll_y"),
        &NESPPU::get_scanline_scroll_y
    );
    
    ClassDB::bind_method(
        D_METHOD("get_scanline_vram_address"),
        &NESPPU::get_scanline_vram_address
    );
   
    ClassDB::bind_method(
        D_METHOD("get_scanline_fine_x"),
        &NESPPU::get_scanline_fine_x
    );

#undef BIND_INT_PROPERTY
#undef BIND_ARRAY_PROPERTY
}


void NESPPU::set_mirroring(int value) {
    mirroring = value;
}

int NESPPU::get_mirroring() const {
    if (mapper != nullptr && mapper->get_mirroring() >= 0) {
        return mapper->get_mirroring();
    }
    return mirroring;
}


void NESPPU::set_four_screen(bool value) {
    four_screen = value;
}

bool NESPPU::get_four_screen() const {
    return four_screen;
}


void NESPPU::_ready() {
    scanline_vram_address.resize(SCANLINES_PER_FRAME, 0);
    scanline_fine_x.resize(SCANLINES_PER_FRAME, 0);
    scanline_scroll_x.resize(SCANLINES_PER_FRAME, 0);
    scanline_scroll_y.resize(SCANLINES_PER_FRAME, 0);
    if (pattern_ram.size() != 0x2000) {
        pattern_ram.resize(0x2000);
        pattern_ram.fill(0);
    }
    if (nametable_ram.size() != 0x0800) {
        nametable_ram.resize(0x0800);
        nametable_ram.fill(0);
    }
    if (palette_ram.size() != 0x20) {
        palette_ram.resize(0x20);
        palette_ram.fill(0);
    }
    if (oam.size() != 0x100) {
        oam.resize(0x100);
        oam.fill(0);
    }
}


void NESPPU::clock(int ppu_cycles) {
    if (ppu_cycles <= 0) {
        return;
    }

    for (int i = 0; i < ppu_cycles; ++i) {
        ++dot;

        bool rendering_enabled = (mask & 0x18) != 0;

        // 1. At dot 256 of visible scanlines (0..239), step Y down by 1 pixel in vram_address
        if (rendering_enabled && scanline >= 0 && scanline < 240 && dot == 256) {
            if ((vram_address & 0x7000) != 0x7000) {
                vram_address += 0x1000;
            } else {
                vram_address &= ~0x7000;
                int coarse_y = (vram_address & 0x03E0) >> 5;
                if (coarse_y == 29) {
                    coarse_y = 0;
                    vram_address ^= 0x0800;
                } else if (coarse_y == 31) {
                    coarse_y = 0;
                } else {
                    coarse_y += 1;
                }
                vram_address = (vram_address & ~0x03E0) | (coarse_y << 5);
            }
        }

        // 2. At dot 257 of visible & pre-render scanlines, copy horizontal bits from t to v
        if (rendering_enabled && (scanline < 240 || scanline == PRE_RENDER_SCANLINE) && dot == 257) {
            vram_address = (vram_address & ~0x041F) | (temporary_address & 0x041F);
        }
        
        if (rendering_enabled && scanline >= 0 && scanline < 240 && dot == 260) {
            if (mapper != nullptr) {
                mapper->scanline_tick();
            }
        }


        // 3. During pre-render scanline dots 280..304, copy vertical bits from t to v
        if (rendering_enabled && scanline == PRE_RENDER_SCANLINE && dot >= 280 && dot <= 304) {
            vram_address = (vram_address & ~0x7BE0) | (temporary_address & 0x7BE0);
        }

        if (scanline == VBLANK_SCANLINE && dot == 1) {
            status |= 0x80;

            if ((control & 0x80) != 0) {
                emit_signal("nmi_requested");
            }
        }

        if (scanline == PRE_RENDER_SCANLINE && dot == 1) {
            status &= 0x1F;
        }

        if (dot >= DOTS_PER_SCANLINE) {
            dot = 0;
            ++scanline;
         
            if (scanline >= SCANLINES_PER_FRAME) {
                scanline = 0;
                ++frame;
            }
        
            if (scanline >= 0 && scanline < 240) {
                emit_signal("scanline_started", scanline);
            }
        }
    }
}

int NESPPU::cpu_read_register(int register_address) {
    int result = open_bus;
    switch (register_address & 7) {
        case 2:
            result = (status & 0xE0) | (open_bus & 0x1F);
            status &= 0x7F;
            write_toggle = false;
            break;
        case 4:
            result = oam_address < oam.size() ? static_cast<int>(oam[oam_address]) : 0;
            break;
        case 7: {
            const int address = vram_address & 0x3FFF;
            const int value = ppu_read(address);
            if (address < 0x3F00) {
                result = read_buffer;
                read_buffer = value;
            } else {
                result = value;
                read_buffer = ppu_read((address - 0x1000) & 0x3FFF);
            }
            vram_address = (vram_address + ((control & 0x04) != 0 ? 32 : 1)) & 0x7FFF;
            break;
        }
        default:
            result = open_bus;
            break;
    }
    open_bus = result & 0xFF;
    return open_bus;
}

void NESPPU::cpu_write_register(int register_address, int value) {
    value &= 0xFF;
    open_bus = value;

    switch (register_address & 7) {
        case 0: {
            const bool nmi_was_enabled = (control & 0x80) != 0;
            control = value;
            temporary_address = (temporary_address & 0xF3FF) | ((value & 3) << 10);
            if (!nmi_was_enabled && (control & 0x80) != 0 && (status & 0x80) != 0) {
                emit_signal("nmi_requested");
            }
            break;
        }
        case 1:
            mask = value;
            break;
        case 3:
            oam_address = value;
            break;
        case 4:
            if (oam.size() < 0x100) {
                oam.resize(0x100);
                oam.fill(0);
            }
            oam.set(oam_address, value);
            oam_address = (oam_address + 1) & 0xFF;
            break;
        case 5:
            if (!write_toggle) {
                scroll_x = value;
                fine_x = value & 7;
                temporary_address = (temporary_address & 0xFFE0) | (value >> 3);
                write_toggle = true;
         
            } else {
                scroll_y = value;
                temporary_address = (temporary_address & 0x8C1F) | ((value & 0xF8) << 2) | ((value & 7) << 12);
                write_toggle = false;
         
            }
            break;
        case 6:
            if (!write_toggle) {
                temporary_address = (temporary_address & 0x00FF) | ((value & 0x3F) << 8);
                write_toggle = true;
            } else {
                temporary_address = (temporary_address & 0x7F00) | value;
                vram_address = temporary_address;
                write_toggle = false;
            }
            break;
        case 7:
            ppu_write(vram_address & 0x3FFF, value);
            vram_address = (vram_address + ((control & 0x04) != 0 ? 32 : 1)) & 0x7FFF;
            break;
        default:
            break;
    }
}

int NESPPU::ppu_read(int address) const {
    address &= 0x3FFF;

    // 1. Pattern Tables ($0000-$1FFF): Let MMC1 select the 4KB/8KB CHR bank or CHR RAM
    if (address < 0x2000) {
        uint8_t mapped = 0;
        if (mapper != nullptr && mapper->ppu_read(address, mapped)) {
            return mapped;
        }
        return address < pattern_ram.size()
            ? static_cast<int>(pattern_ram[address])
            : 0;
    }

    // 2. Nametables ($2000-$3EFF): Use MMC1's active mirroring mode
    if (address < 0x3F00) {
        address = (address - 0x2000) & 0x0FFF;

        int table = address / 0x400;
        int offset = address & 0x3FF;
        int active_mirroring = get_mirroring();
        int physical_table;

        if (four_screen) {
            physical_table = table;
        } else if (active_mirroring == 0) {
            physical_table = table / 2; // Horizontal
        } else if (active_mirroring == 1) {
            physical_table = table % 2; // Vertical
        } else if (active_mirroring == 2) {
            physical_table = 0;         // Single-screen lower ($2000)
        } else {
            physical_table = 1;         // Single-screen upper ($2400)
        }

        int physical = physical_table * 0x400 + offset;
        return physical < nametable_ram.size()
            ? static_cast<int>(nametable_ram[physical])
            : 0;
    }

    // 3. Palette RAM ($3F00-$3FFF)
    int palette_index = address & 0x1F;
    if ((palette_index & 0x13) == 0x10) {
        palette_index &= ~0x10;
    }

    return palette_index < palette_ram.size()
        ? static_cast<int>(palette_ram[palette_index])
        : 0;
}

void NESPPU::ppu_write(int address, int value) {
    address &= 0x3FFF;
    value &= 0xFF;

    // 1. Pattern Tables ($0000-$1FFF): Essential for Zelda & Metroid (they use CHR RAM!)
    if (address < 0x2000) {
        if (mapper != nullptr && mapper->ppu_write(address, static_cast<uint8_t>(value))) {
            return;
        }
        if (address < pattern_ram.size()) {
            pattern_ram.set(address, value);
        }
        return;
    }

    // 2. Nametables ($2000-$3EFF): Write using MMC1's active mirroring mode
    if (address < 0x3F00) {
        address = (address - 0x2000) & 0x0FFF;

        int table = address / 0x400;
        int offset = address & 0x3FF;
        int active_mirroring = get_mirroring();
        int physical_table;

        if (four_screen) {
            physical_table = table;
        } else if (active_mirroring == 0) {
            physical_table = table / 2; // Horizontal
        } else if (active_mirroring == 1) {
            physical_table = table % 2; // Vertical
        } else if (active_mirroring == 2) {
            physical_table = 0;         // Single-screen lower ($2000)
        } else {
            physical_table = 1;         // Single-screen upper ($2400)
        }

        int physical = physical_table * 0x400 + offset;
        if (physical < nametable_ram.size()) {
            nametable_ram.set(physical, value);
        }
        return;
    }

    // 3. Palette RAM ($3F00-$3FFF)
    int palette_index = address & 0x1F;
    if ((palette_index & 0x13) == 0x10) {
        palette_index &= ~0x10;
    }

    if (palette_index < palette_ram.size()) {
        palette_ram.set(palette_index, value);
    }
}

int NESPPU::get_control() const { return control; }
void NESPPU::set_control(int value) { control = value & 0xFF; }
int NESPPU::get_mask() const { return mask; }
void NESPPU::set_mask(int value) { mask = value & 0xFF; }
int NESPPU::get_status() const { return status; }
void NESPPU::set_status(int value) { status = value & 0xFF; }
int NESPPU::get_oam_address() const { return oam_address; }
void NESPPU::set_oam_address(int value) { oam_address = value & 0xFF; }
PackedByteArray NESPPU::get_pattern_ram() const { return pattern_ram; }
void NESPPU::set_pattern_ram(const PackedByteArray &value) { pattern_ram = value; }
PackedByteArray NESPPU::get_nametable_ram() const { return nametable_ram; }
void NESPPU::set_nametable_ram(const PackedByteArray &value) { nametable_ram = value; }
PackedByteArray NESPPU::get_palette_ram() const { return palette_ram; }
void NESPPU::set_palette_ram(const PackedByteArray &value) { palette_ram = value; }
PackedByteArray NESPPU::get_oam() const { return oam; }
void NESPPU::set_oam(const PackedByteArray &value) { oam = value; }
int NESPPU::get_vram_address() const { return vram_address; }
void NESPPU::set_vram_address(int value) { vram_address = value & 0x7FFF; }
int NESPPU::get_temporary_address() const { return temporary_address; }
void NESPPU::set_temporary_address(int value) { temporary_address = value & 0x7FFF; }
int NESPPU::get_fine_x() const { return fine_x; }
void NESPPU::set_fine_x(int value) { fine_x = value & 7; }
int NESPPU::get_scroll_x() const { return scroll_x; }
void NESPPU::set_scroll_x(int value) { scroll_x = value & 0xFF; }
int NESPPU::get_scroll_y() const { return scroll_y; }
void NESPPU::set_scroll_y(int value) { scroll_y = value & 0xFF; }
bool NESPPU::get_write_toggle() const { return write_toggle; }
void NESPPU::set_write_toggle(bool value) { write_toggle = value; }
int NESPPU::get_read_buffer() const { return read_buffer; }
void NESPPU::set_read_buffer(int value) { read_buffer = value & 0xFF; }
int NESPPU::get_open_bus() const { return open_bus; }
void NESPPU::set_open_bus(int value) { open_bus = value & 0xFF; }
int NESPPU::get_dot() const { return dot; }
void NESPPU::set_dot(int value) { dot = value; }
int NESPPU::get_scanline() const { return scanline; }
void NESPPU::set_scanline(int value) { scanline = value; }
int NESPPU::get_frame() const { return frame; }
void NESPPU::set_frame(int value) { frame = value; }



void NESPPU::test_mirroring() {
    UtilityFunctions::print("PPU mirroring: ", mirroring);
    UtilityFunctions::print("Four screen: ", four_screen);
    UtilityFunctions::print("Nametable RAM size: ", nametable_ram.size());
    nametable_ram.resize(4096);
    nametable_ram.fill(0);

    ppu_write(0x2000, 0x12);
    ppu_write(0x2400, 0x34);

    UtilityFunctions::print("2000: ", ppu_read(0x2000));
    UtilityFunctions::print("2400: ", ppu_read(0x2400));
    UtilityFunctions::print("2800: ", ppu_read(0x2800));
    UtilityFunctions::print("2C00: ", ppu_read(0x2C00));
}

PackedInt32Array NESPPU::get_scanline_scroll_x() const {
    PackedInt32Array result;
    result.resize(scanline_scroll_x.size());

    for (int i = 0; i < scanline_scroll_x.size(); ++i) {
        result.set(i, scanline_scroll_x[i]);
    }

    return result;
}

PackedInt32Array NESPPU::get_scanline_scroll_y() const {
    PackedInt32Array result;
    result.resize(scanline_scroll_y.size());

    for (int i = 0; i < scanline_scroll_y.size(); ++i) {
        result.set(i, scanline_scroll_y[i]);
    }

    return result;
}

PackedInt32Array NESPPU::get_scanline_vram_address() const {
    PackedInt32Array result;
    result.resize(scanline_vram_address.size());

    for (int i = 0; i < scanline_vram_address.size(); ++i) {
        result.set(i, scanline_vram_address[i]);
    }

    return result;
}

PackedInt32Array NESPPU::get_scanline_fine_x() const {
    PackedInt32Array result;
    result.resize(scanline_fine_x.size());

    for (int i = 0; i < scanline_fine_x.size(); ++i) {
        result.set(i, scanline_fine_x[i]);
    }

    return result;
}
