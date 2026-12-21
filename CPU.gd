
extends Node

# NES Ricoh 2A03 CPU — initial implementation
@onready var ppu: NESPPU = $PPU


var A: int = 0
var X: int = 0
var Y: int = 0
var PC: int = 0
var SP: int = 0xFD

var nmi_pending: bool = false

var C_flag: bool = false
var Z_flag: bool = false
var I_flag: bool = true
var D_flag: bool = false
var V_flag: bool = false
var N_flag: bool = false

var cycles: int = 0
var memory: PackedByteArray = PackedByteArray()


var debug_instruction_count = 0
var prg_rom
var last_opcode_supported: bool = true
var suppress_unknown_opcode_warnings: bool = false
const CPU_FREQUENCY: float = 1789773.0
const MAX_INSTRUCTIONS_PER_FRAME: int = 50000

var rom_loaded: bool = false
var cycle_accumulator: float = 0.0

# NES controller 1 ($4016)
var controller_strobe: bool = false
var controller_buttons: int = 0
var controller_shift_register: int = 0


func _input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo:
		print("Key pressed: ", event.as_text())


func _ready() -> void:
	memory.resize(65536)
	memory.fill(0)

	if ppu != null:
		ppu.nmi_requested.connect(_on_ppu_nmi_requested)


func _on_ppu_nmi_requested() -> void:
	nmi_pending = true


func _process(delta: float) -> void:
	if not rom_loaded:
		return

	cycle_accumulator += delta * CPU_FREQUENCY

	var instruction_count: int = 0

	while cycle_accumulator > 0.0:
		if instruction_count >= MAX_INSTRUCTIONS_PER_FRAME:
			break

		# DMA stalls consume CPU time without executing instructions.
		if dma_stall_cycles > 0:
			var stall_cycles: int = mini(
				dma_stall_cycles,
				int(ceil(cycle_accumulator))
			)

			if stall_cycles <= 0:
				break

			dma_stall_cycles -= stall_cycles
			cycles += stall_cycles

			ppu.clock(stall_cycles * 3)

			cycle_accumulator -= float(stall_cycles)
			continue

		var old_cycles: int = cycles
		CPU_step()

		var elapsed_cycles: int = cycles - old_cycles

		if elapsed_cycles <= 0:
			push_error("CPU instruction did not advance the cycle counter.")
			rom_loaded = false
			return

		if ppu != null:
			ppu.call("clock", elapsed_cycles * 3)

		cycle_accumulator -= float(elapsed_cycles)
		instruction_count += 1

# Temporary flat memory. Later, replace this with a NES bus.
#func read_byte(address: int) -> int:
#	return memory[address & 0xFFFF]
func read_byte(address: int) -> int:
	address &= 0xFFFF
	
	if address == 0x4016:
		return read_controller()
	
	if address >= 0x2000 and address <= 0x3FFF:
		var register_address: int = (
			0x2000 + ((address - 0x2000) % 8)
		)
		return ppu.cpu_read_register(register_address)

	return memory[address]


func write_byte(address: int, value: int) -> void:
	address &= 0xFFFF
	value &= 0xFF
	
	if address == 0x4016:
		write_controller(value)
		return
	
	if address == 0x4014:
		perform_oam_dma(value)
		return
	
	if address >= 0x2000 and address <= 0x3FFF:
		var register_address: int = (
			0x2000 + ((address - 0x2000) % 8)
		)
		ppu.cpu_write_register(register_address, value)
		return

	memory[address] = value

func fetch_byte() -> int:
	var value: int = read_byte(PC)
	PC = (PC + 1) & 0xFFFF
	return value


func fetch_word() -> int:
	var low: int = fetch_byte()
	var high: int = fetch_byte()
	return low | (high << 8)


func int_flags(value: int) -> void:
	value &= 0xFF
	Z_flag = value == 0
	N_flag = (value & 0x80) != 0


func set_nz(value: int) -> int:
	value &= 0xFF
	int_flags(value)
	return value


func push_byte(value: int) -> void:
	write_byte(0x100 | SP, value)
	SP = (SP - 1) & 0xFF


func pop_byte() -> int:
	SP = (SP + 1) & 0xFF
	return read_byte(0x100 | SP)


func push_word(value: int) -> void:
	push_byte((value >> 8) & 0xFF)
	push_byte(value & 0xFF)


func pop_word() -> int:
	var low: int = pop_byte()
	var high: int = pop_byte()
	return low | (high << 8)


func get_status() -> int:
	var status: int = 0x20
	if C_flag:
		status |= 0x01
	if Z_flag:
		status |= 0x02
	if I_flag:
		status |= 0x04
	if D_flag:
		status |= 0x08
	if V_flag:
		status |= 0x40
	if N_flag:
		status |= 0x80
	return status


func set_status(value: int) -> void:
	C_flag = (value & 0x01) != 0
	Z_flag = (value & 0x02) != 0
	I_flag = (value & 0x04) != 0
	D_flag = (value & 0x08) != 0
	V_flag = (value & 0x40) != 0
	N_flag = (value & 0x80) != 0


func reset() -> void:
	nmi_pending = false
	A = 0
	X = 0
	Y = 0
	SP = 0xFD

	C_flag = false
	Z_flag = false
	I_flag = true
	D_flag = false
	V_flag = false
	N_flag = false

	cycles = 0
	PC = read_byte(0xFFFC) | (read_byte(0xFFFD) << 8)


func load_program(program: PackedByteArray,
		start_address: int = 0x8000) -> void:
	for i in range(program.size()):
		write_byte(start_address + i, program[i])

	write_byte(0xFFFC, start_address & 0xFF)
	write_byte(0xFFFD, (start_address >> 8) & 0xFF)
	reset()


func branch(condition: bool) -> void:
	var offset: int = fetch_byte()

	if condition:
		if offset >= 0x80:
			offset -= 0x100

		var old_pc: int = PC
		PC = (PC + offset) & 0xFFFF
		cycles += 1

		if (old_pc & 0xFF00) != (PC & 0xFF00):
			cycles += 1


func compare_register(register: int, value: int) -> void:
	var result: int = register - value
	C_flag = register >= value
	Z_flag = (result & 0xFF) == 0
	N_flag = (result & 0x80) != 0


func adc(value: int) -> void:
	# The NES CPU ignores decimal-mode arithmetic.
	value &= 0xFF

	var result: int = A + value + int(C_flag)

	V_flag = ((~(A ^ value) & (A ^ result) & 0x80) != 0)
	C_flag = result > 0xFF
	A = set_nz(result)


func sbc(value: int) -> void:
	value &= 0xFF

	var result: int = A + (value ^ 0xFF) + int(C_flag)

	V_flag = (((A ^ result) & (A ^ value) & 0x80) != 0)
	C_flag = result > 0xFF
	A = set_nz(result)


func CPU_step() -> void:
	if nmi_pending:
		nmi_pending = false

		# Save the address of the next instruction.
		push_word(PC)

		# Push processor status with the Break flag clear.
		# get_status() already keeps the unused bit 5 set.
		push_byte(get_status() & 0xEF)

		I_flag = true

		# Load the NMI handler address from $FFFA-$FFFB.
		PC = read_byte(0xFFFA) | (read_byte(0xFFFB) << 8)

		cycles += 7
		return

	var opcode: int = fetch_byte()
	match opcode:
		# LDA — Load accumulator
		0xA9:
			A = set_nz(fetch_byte())
			cycles += 2
		0xA5:
			A = set_nz(read_byte(fetch_byte()))
			cycles += 3
		0xAD:
			A = set_nz(read_byte(fetch_word()))
			cycles += 4

		# LDX / LDY — Load index registers
		0xA2:
			X = set_nz(fetch_byte())
			cycles += 2
		0xA0:
			Y = set_nz(fetch_byte())
			cycles += 2

		# STA — Store accumulator
		0x85:
			write_byte(fetch_byte(), A)
			cycles += 3
		0x8D:
			write_byte(fetch_word(), A)
			cycles += 4

		# STX / STY — Store index registers
		0x86:
			write_byte(fetch_byte(), X)
			cycles += 3
		0x84:
			write_byte(fetch_byte(), Y)
			cycles += 3

		# TAX, TAY, TXA, TYA, TSX, TXS
		0xAA:
			X = set_nz(A)
			cycles += 2
		0xA8:
			Y = set_nz(A)
			cycles += 2
		0x8A:
			A = set_nz(X)
			cycles += 2
		0x98:
			A = set_nz(Y)
			cycles += 2
		0xBA:
			X = set_nz(SP)
			cycles += 2
		0x9A:
			SP = X
			cycles += 2

		# INX, INY, DEX, DEY
		0xE8:
			X = set_nz(X + 1)
			cycles += 2
		0xC8:
			Y = set_nz(Y + 1)
			cycles += 2
		0xCA:
			X = set_nz(X - 1)
			cycles += 2
		0x88:
			Y = set_nz(Y - 1)
			cycles += 2

		# ADC / SBC immediate
		0x69:
			adc(fetch_byte())
			cycles += 2
		0xE9, 0xEB:
			sbc(fetch_byte())
			cycles += 2

		# AND, ORA, EOR immediate
		0x29:
			A = set_nz(A & fetch_byte())
			cycles += 2
		0x09:
			A = set_nz(A | fetch_byte())
			cycles += 2
		0x49:
			A = set_nz(A ^ fetch_byte())
			cycles += 2

		# CMP, CPX, CPY immediate
		0xC9:
			compare_register(A, fetch_byte())
			cycles += 2
		0xE0:
			compare_register(X, fetch_byte())
			cycles += 2
		0xC0:
			compare_register(Y, fetch_byte())
			cycles += 2

		# JMP absolute
		0x4C:
			PC = fetch_word()
			cycles += 3

		# JSR / RTS
		0x20:
			var target: int = fetch_word()
			push_word(PC - 1)
			PC = target
			cycles += 6
		0x60:
			PC = (pop_word() + 1) & 0xFFFF
			cycles += 6

		# PHA, PLA, PHP, PLP
		0x48:
			push_byte(A)
			cycles += 3
		0x68:
			A = set_nz(pop_byte())
			cycles += 4
		0x08:
			push_byte(get_status() | 0x30)
			cycles += 3
		0x28:
			set_status(pop_byte())
			cycles += 4

		# CLC, SEC, CLI, SEI, CLV, CLD, SED
		0x18:
			C_flag = false
			cycles += 2
		0x38:
			C_flag = true
			cycles += 2
		0x58:
			I_flag = false
			cycles += 2
		0x78:
			I_flag = true
			cycles += 2
		0xB8:
			V_flag = false
			cycles += 2
		0xD8:
			D_flag = false
			cycles += 2
		0xF8:
			D_flag = true
			cycles += 2

		# Conditional branches
		0xF0: # BEQ
			branch(Z_flag)
			cycles += 2
		0xD0: # BNE
			branch(not Z_flag)
			cycles += 2
		0x10: # BPL
			branch(not N_flag)
			cycles += 2
		0x30: # BMI
			branch(N_flag)
			cycles += 2
		0x90: # BCC
			branch(not C_flag)
			cycles += 2
		0xB0: # BCS
			branch(C_flag)
			cycles += 2
		0x50: # BVC
			branch(not V_flag)
			cycles += 2
		0x70: # BVS
			branch(V_flag)
			cycles += 2

		# NOP
		0xEA:
			cycles += 2


		# ORA — Logical OR with accumulator
		0x01:
			A = set_nz(A | read_indirect_x())
			cycles += 6
		0x05:
			A = set_nz(A | read_zero_page())
			cycles += 3
		0x0D:
			A = set_nz(A | read_absolute())
			cycles += 4
		0x11:
			A = set_nz(A | read_indirect_y())
			cycles += 5
		0x15:
			A = set_nz(A | read_zero_page_x())
			cycles += 4
		0x19:
			A = set_nz(A | read_absolute_y())
			cycles += 4
		0x1D:
			A = set_nz(A | read_absolute_x())
			cycles += 4

		# AND — Logical AND with accumulator
		0x21:
			A = set_nz(A & read_indirect_x())
			cycles += 6
		0x25:
			A = set_nz(A & read_zero_page())
			cycles += 3
		0x2D:
			A = set_nz(A & read_absolute())
			cycles += 4
		0x31:
			A = set_nz(A & read_indirect_y())
			cycles += 5
		0x35:
			A = set_nz(A & read_zero_page_x())
			cycles += 4
		0x39:
			A = set_nz(A & read_absolute_y())
			cycles += 4
		0x3D:
			A = set_nz(A & read_absolute_x())
			cycles += 4

		# EOR — Exclusive OR with accumulator
		0x41:
			A = set_nz(A ^ read_indirect_x())
			cycles += 6
		0x45:
			A = set_nz(A ^ read_zero_page())
			cycles += 3
		0x4D:
			A = set_nz(A ^ read_absolute())
			cycles += 4
		0x51:
			A = set_nz(A ^ read_indirect_y())
			cycles += 5
		0x55:
			A = set_nz(A ^ read_zero_page_x())
			cycles += 4
		0x59:
			A = set_nz(A ^ read_absolute_y())
			cycles += 4
		0x5D:
			A = set_nz(A ^ read_absolute_x())
			cycles += 4

		# ADC — Add with carry
		0x61:
			adc(read_indirect_x())
			cycles += 6
		0x65:
			adc(read_zero_page())
			cycles += 3
		0x6D:
			adc(read_absolute())
			cycles += 4
		0x71:
			adc(read_indirect_y())
			cycles += 5
		0x75:
			adc(read_zero_page_x())
			cycles += 4
		0x79:
			adc(read_absolute_y())
			cycles += 4
		0x7D:
			adc(read_absolute_x())
			cycles += 4

		# CMP — Compare accumulator
		0xC1:
			compare_register(A, read_indirect_x())
			cycles += 6
		0xC5:
			compare_register(A, read_zero_page())
			cycles += 3
		0xCD:
			compare_register(A, read_absolute())
			cycles += 4
		0xD1:
			compare_register(A, read_indirect_y())
			cycles += 5
		0xD5:
			compare_register(A, read_zero_page_x())
			cycles += 4
		0xD9:
			compare_register(A, read_absolute_y())
			cycles += 4
		0xDD:
			compare_register(A, read_absolute_x())
			cycles += 4

		# SBC — Subtract with carry
		0xE1:
			sbc(read_indirect_x())
			cycles += 6
		0xE5:
			sbc(read_zero_page())
			cycles += 3
		0xED:
			sbc(read_absolute())
			cycles += 4
		0xF1:
			sbc(read_indirect_y())
			cycles += 5
		0xF5:
			sbc(read_zero_page_x())
			cycles += 4
		0xF9:
			sbc(read_absolute_y())
			cycles += 4
		0xFD:
			sbc(read_absolute_x())
			cycles += 4

		# CPX — Compare X register
		0xE4:
			compare_register(X, read_zero_page())
			cycles += 3
		0xEC:
			compare_register(X, read_absolute())
			cycles += 4

		# CPY — Compare Y register
		0xC4:
			compare_register(Y, read_zero_page())
			cycles += 3
		0xCC:
			compare_register(Y, read_absolute())
			cycles += 4

		# BIT — Test bits in memory
		0x24:
			var bit_value: int = read_zero_page()
			Z_flag = (A & bit_value) == 0
			N_flag = (bit_value & 0x80) != 0
			V_flag = (bit_value & 0x40) != 0
			cycles += 3
		0x2C:
			var bit_value_abs: int = read_absolute()
			Z_flag = (A & bit_value_abs) == 0
			N_flag = (bit_value_abs & 0x80) != 0
			V_flag = (bit_value_abs & 0x40) != 0
			cycles += 4



		# ASL — Arithmetic shift left
		0x0A:
			A = asl(A)
			cycles += 2
		0x06:
			var asl_zp: int = fetch_byte()
			write_byte(asl_zp, asl(read_byte(asl_zp)))
			cycles += 5
		0x0E:
			var asl_abs: int = fetch_word()
			write_byte(asl_abs, asl(read_byte(asl_abs)))
			cycles += 6
		0x16:
			var asl_zpx: int = (fetch_byte() + X) & 0xFF
			write_byte(asl_zpx, asl(read_byte(asl_zpx)))
			cycles += 6
		0x1E:
			var asl_absx: int = (fetch_word() + X) & 0xFFFF
			write_byte(asl_absx, asl(read_byte(asl_absx)))
			cycles += 7

		# LSR — Logical shift right
		0x4A:
			A = lsr(A)
			cycles += 2
		0x46:
			var lsr_zp: int = fetch_byte()
			write_byte(lsr_zp, lsr(read_byte(lsr_zp)))
			cycles += 5
		0x4E:
			var lsr_abs: int = fetch_word()
			write_byte(lsr_abs, lsr(read_byte(lsr_abs)))
			cycles += 6
		0x56:
			var lsr_zpx: int = (fetch_byte() + X) & 0xFF
			write_byte(lsr_zpx, lsr(read_byte(lsr_zpx)))
			cycles += 6
		0x5E:
			var lsr_absx: int = (fetch_word() + X) & 0xFFFF
			write_byte(lsr_absx, lsr(read_byte(lsr_absx)))
			cycles += 7

		# ROL — Rotate left through carry
		0x2A:
			A = rol(A)
			cycles += 2
		0x26:
			var rol_zp: int = fetch_byte()
			write_byte(rol_zp, rol(read_byte(rol_zp)))
			cycles += 5
		0x2E:
			var rol_abs: int = fetch_word()
			write_byte(rol_abs, rol(read_byte(rol_abs)))
			cycles += 6
		0x36:
			var rol_zpx: int = (fetch_byte() + X) & 0xFF
			write_byte(rol_zpx, rol(read_byte(rol_zpx)))
			cycles += 6
		0x3E:
			var rol_absx: int = (fetch_word() + X) & 0xFFFF
			write_byte(rol_absx, rol(read_byte(rol_absx)))
			cycles += 7

		# ROR — Rotate right through carry
		0x6A:
			A = ror(A)
			cycles += 2
		0x66:
			var ror_zp: int = fetch_byte()
			write_byte(ror_zp, ror(read_byte(ror_zp)))
			cycles += 5
		0x6E:
			var ror_abs: int = fetch_word()
			write_byte(ror_abs, ror(read_byte(ror_abs)))
			cycles += 6
		0x76:
			var ror_zpx: int = (fetch_byte() + X) & 0xFF
			write_byte(ror_zpx, ror(read_byte(ror_zpx)))
			cycles += 6
		0x7E:
			var ror_absx: int = (fetch_word() + X) & 0xFFFF
			write_byte(ror_absx, ror(read_byte(ror_absx)))
			cycles += 7


		# STA — Store accumulator
		0x81:
			write_byte(indirect_x_address(), A)
			cycles += 6
		0x91:
			write_byte(indirect_y_address(), A)
			cycles += 6
		0x95:
			var sta_zpx: int = (fetch_byte() + X) & 0xFF
			write_byte(sta_zpx, A)
			cycles += 4
		0x99:
			var sta_absy: int = (fetch_word() + Y) & 0xFFFF
			write_byte(sta_absy, A)
			cycles += 5
		0x9D:
			var sta_absx: int = (fetch_word() + X) & 0xFFFF
			write_byte(sta_absx, A)
			cycles += 5

		# STX — Store X register
		0x8E:
			write_byte(fetch_word(), X)
			cycles += 4
		0x96:
			var stx_zpy: int = (fetch_byte() + Y) & 0xFF
			write_byte(stx_zpy, X)
			cycles += 4

		# STY — Store Y register
		0x8C:
			write_byte(fetch_word(), Y)
			cycles += 4
		0x94:
			var sty_zpx: int = (fetch_byte() + X) & 0xFF
			write_byte(sty_zpx, Y)
			cycles += 4

		# LDA — Load accumulator
		0xA1:
			A = set_nz(read_indirect_x())
			cycles += 6
		0xB1:
			A = set_nz(read_indirect_y())
			cycles += 5
		0xB5:
			A = set_nz(read_zero_page_x())
			cycles += 4
		0xB9:
			A = set_nz(read_absolute_y())
			cycles += 4
		0xBD:
			A = set_nz(read_absolute_x())
			cycles += 4

		# LDX — Load X register
		0xA6:
			X = set_nz(read_zero_page())
			cycles += 3
		0xAE:
			X = set_nz(read_absolute())
			cycles += 4
		0xB6:
			X = set_nz(read_zero_page_y())
			cycles += 4
		0xBE:
			X = set_nz(read_absolute_y())
			cycles += 4

		# LDY — Load Y register
		0xA4:
			Y = set_nz(read_zero_page())
			cycles += 3
		0xAC:
			Y = set_nz(read_absolute())
			cycles += 4
		0xB4:
			Y = set_nz(read_zero_page_x())
			cycles += 4
		0xBC:
			Y = set_nz(read_absolute_x())
			cycles += 4


		0xC6: # DEC zero page
			var address: int = fetch_byte()
			write_byte(address, set_nz(read_byte(address) - 1))
			cycles += 5

		0xCE: # DEC absolute
			var address: int = fetch_word()
			write_byte(address, set_nz(read_byte(address) - 1))
			cycles += 6

		0xD6: # DEC zero page,X
			var address: int = (fetch_byte() + X) & 0xFF
			write_byte(address, set_nz(read_byte(address) - 1))
			cycles += 6

		0xDE: # DEC absolute,X
			var address: int = (fetch_word() + X) & 0xFFFF
			write_byte(address, set_nz(read_byte(address) - 1))
			cycles += 7

		0xE6: # INC zero page
			var address: int = fetch_byte()
			write_byte(address, set_nz(read_byte(address) + 1))
			cycles += 5

		0xEE: # INC absolute
			var address: int = fetch_word()
			write_byte(address, set_nz(read_byte(address) + 1))
			cycles += 6

		0xF6: # INC zero page,X
			var address: int = (fetch_byte() + X) & 0xFF
			write_byte(address, set_nz(read_byte(address) + 1))
			cycles += 6

		0xFE: # INC absolute,X
			var address: int = (fetch_word() + X) & 0xFFFF
			write_byte(address, set_nz(read_byte(address) + 1))
			cycles += 7

		0x00: # BRK
			PC = (PC + 1) & 0xFFFF
			push_word(PC)
			push_byte(get_status() | 0x30)
			I_flag = true
			PC = read_byte(0xFFFE) | (read_byte(0xFFFF) << 8)
			cycles += 7

		0x40: # RTI
			set_status(pop_byte() & 0xEF)
			PC = pop_word()
			cycles += 6

		# JMP indirect
		0x6C:
			var pointer: int = fetch_word()
			var low: int = read_byte(pointer)
			# Reproduce the original 6502 page-boundary bug.
			var high_address: int = (
				(pointer & 0xFF00) |
				((pointer + 1) & 0x00FF)
			)
			var high: int = read_byte(high_address)
			PC = low | (high << 8)
			cycles += 5
		_:

			if not suppress_unknown_opcode_warnings:
				push_warning(
					"Unknown or unimplemented opcode $%02X at $%04X"
					% [opcode, (PC - 1) & 0xFFFF]
				)




func read_zero_page() -> int:
	return read_byte(fetch_byte())


func read_zero_page_x() -> int:
	return read_byte((fetch_byte() + X) & 0xFF)


func read_zero_page_y() -> int:
	return read_byte((fetch_byte() + Y) & 0xFF)


func read_absolute() -> int:
	return read_byte(fetch_word())


func read_absolute_x() -> int:
	var address: int = fetch_word()
	var final_address: int = (address + X) & 0xFFFF

	if (address & 0xFF00) != (final_address & 0xFF00):
		cycles += 1

	return read_byte(final_address)


func read_absolute_y() -> int:
	var address: int = fetch_word()
	var final_address: int = (address + Y) & 0xFFFF

	if (address & 0xFF00) != (final_address & 0xFF00):
		cycles += 1

	return read_byte(final_address)



func indirect_x_address() -> int:
	var pointer: int = (fetch_byte() + X) & 0xFF
	var low: int = read_byte(pointer)
	var high: int = read_byte((pointer + 1) & 0xFF)
	return low | (high << 8)


func indirect_y_address() -> int:
	var pointer: int = fetch_byte()
	var low: int = read_byte(pointer)
	var high: int = read_byte((pointer + 1) & 0xFF)
	var address: int = low | (high << 8)
	return (address + Y) & 0xFFFF


func read_indirect_x() -> int:
	return read_byte(indirect_x_address())


func read_indirect_y() -> int:
	var address: int = indirect_y_address()
	var base: int = (address - Y) & 0xFFFF

	if (base & 0xFF00) != (address & 0xFF00):
		cycles += 1

	return read_byte(address)


func asl(value: int) -> int:
	C_flag = (value & 0x80) != 0
	return set_nz(value << 1)


func lsr(value: int) -> int:
	C_flag = (value & 0x01) != 0
	return set_nz(value >> 1)


func rol(value: int) -> int:
	var old_carry: int = int(C_flag)
	C_flag = (value & 0x80) != 0
	return set_nz((value << 1) | old_carry)


func ror(value: int) -> int:
	var old_carry: int = int(C_flag)
	C_flag = (value & 0x01) != 0
	return set_nz((value >> 1) | (old_carry << 7))




func load_ines_rom(path: String) -> bool:
	var file := FileAccess.open(path, FileAccess.READ)

	if file == null:
		push_error("Could not open ROM: " + path)
		return false

	var data: PackedByteArray = file.get_buffer(file.get_length())
	file.close()

	if data.size() < 16:
		push_error("ROM is too small to contain an iNES header.")
		return false

	if data[0] != 0x4E or data[1] != 0x45 \
	or data[2] != 0x53 or data[3] != 0x1A:
		push_error("Invalid iNES header.")
		return false

	var prg_banks: int = data[4]
	var chr_banks: int = data[5]
	var flags6: int = data[6]
	var flags7: int = data[7]

	var mapper: int = (flags6 >> 4) | (flags7 & 0xF0)

	if mapper != 0:
		push_error("Unsupported mapper: " + str(mapper))
		return false

	if prg_banks != 1 and prg_banks != 2:
		push_error("NROM requires 1 or 2 PRG banks.")
		return false

	var prg_size: int = prg_banks * 16384
	var chr_size: int = chr_banks * 8192
	var offset: int = 16

	if (flags6 & 0x04) != 0:
		offset += 512

	if data.size() < offset + prg_size + chr_size:
		push_error("ROM data is incomplete.")
		return false

	# Clear the CPU's temporary memory image.
	memory.fill(0)

	# Map PRG ROM at $8000-$FFFF.
	# A 16 KB NROM cartridge is mirrored in both halves.
	for i in range(32768):
		memory[0x8000 + i] = data[offset + (i % prg_size)]

	offset += prg_size

	# Load CHR ROM, or initialize 8 KB of CHR RAM.
	# This assumes the existing PPU uses pattern_ram for $0000-$1FFF.
	if has_node("PPU"):
		var ppu_node = get_node("PPU")
		ppu_node.pattern_ram.resize(8192)
		ppu_node.pattern_ram.fill(0)

		if chr_size > 0:
			for i in range(chr_size):
				ppu_node.pattern_ram[i] = data[offset + i]

	# Reset CPU state using the cartridge's reset vector.
	reset()

	print("Loaded ROM: ", path.get_file())
	print("Mapper: ", mapper)
	print("PRG size: ", prg_size, " bytes")
	print("CHR size: ", chr_size, " bytes")
	print("Reset address: $%04X" % PC)

	cycle_accumulator = 0.0
	rom_loaded = true

	return true


func latch_controller() -> void:
	controller_buttons = 0
	if Input.is_key_pressed(KEY_Z):
		controller_buttons |= 0x01
	if Input.is_key_pressed(KEY_X):
		controller_buttons |= 0x02
	if Input.is_key_pressed(KEY_SHIFT):
		controller_buttons |= 0x04
	if Input.is_key_pressed(KEY_P):
		controller_buttons |= 0x08
	if Input.is_key_pressed(KEY_UP):
		controller_buttons |= 0x10
	if Input.is_key_pressed(KEY_DOWN):
		controller_buttons |= 0x20
	if Input.is_key_pressed(KEY_LEFT):
		controller_buttons |= 0x40
	if Input.is_key_pressed(KEY_RIGHT):
		controller_buttons |= 0x80

	controller_shift_register = controller_buttons
	print("Controller latched: $%02X" % controller_buttons)


func read_controller() -> int:
	var result: int

	if controller_strobe:
		latch_controller()
		result = controller_buttons & 1
	else:
		result = controller_shift_register & 1
		controller_shift_register = (controller_shift_register >> 1) | 0x80

	return 0x40 | result


func write_controller(value: int) -> void:
	var new_strobe: bool = (value & 1) != 0

	if controller_strobe and not new_strobe:
		latch_controller()

	controller_strobe = new_strobe

	if controller_strobe:
		latch_controller()


var dma_stall_cycles: int = 0


func perform_oam_dma(page: int) -> void:
	var source_address: int = (page & 0xFF) << 8
	var destination: int = int(ppu.get("oam_address"))
	var oam: PackedByteArray = ppu.get("oam")

	for i in range(256):
		var value: int = read_byte(source_address + i)
		oam[(destination + i) & 0xFF] = value

	ppu.set("oam", oam)
	ppu.set("oam_address", (destination + 256) & 0xFF)

	# DMA takes 513 or 514 CPU cycles, depending on alignment.
	dma_stall_cycles += 513 + (cycles & 1)
