#include "nes_apu.h"

#include <godot_cpp/classes/audio_stream_generator.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <algorithm>

using namespace godot;

static constexpr uint8_t LENGTH_TABLE[32] = {
	10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
	12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30
};

static constexpr uint8_t DUTY_TABLE[4][8] = {
	{0, 1, 0, 0, 0, 0, 0, 0},
	{0, 1, 1, 0, 0, 0, 0, 0},
	{0, 1, 1, 1, 1, 0, 0, 0},
	{1, 0, 0, 1, 1, 1, 1, 1}
};

static constexpr uint8_t TRIANGLE_TABLE[32] = {
	15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0,
	0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
};

static constexpr uint16_t NOISE_PERIOD_TABLE[16] = {
	4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068
};

// ============================================================================
// Pulse Channel
// ============================================================================
void NESAPU::PulseChannel::clock_timer() {
	if (timer_value == 0) {
		timer_value = timer_period;
		duty_step = (duty_step + 1) & 7;
	} else {
		--timer_value;
	}
}

void NESAPU::PulseChannel::clock_envelope() {
	if (envelope_start) {
		envelope_start = false;
		envelope_decay = 15;
		envelope_divider = volume;
	} else {
		if (envelope_divider == 0) {
			envelope_divider = volume;
			if (envelope_decay > 0) {
				--envelope_decay;
			} else if (length_halt) {
				envelope_decay = 15;
			}
		} else {
			--envelope_divider;
		}
	}
}

void NESAPU::PulseChannel::clock_length() {
	if (!length_halt && length_counter > 0) {
		--length_counter;
	}
}

void NESAPU::PulseChannel::clock_sweep() {
	uint16_t change = timer_period >> sweep_shift;
	uint16_t target = sweep_negate
		? (timer_period - change - (is_channel_1 ? 1 : 0))
		: (timer_period + change);

	if (sweep_divider == 0 && sweep_enabled && sweep_shift > 0 && timer_period >= 8 && target <= 0x7FF) {
		timer_period = target;
	}
	if (sweep_divider == 0 || sweep_reload) {
		sweep_divider = sweep_period;
		sweep_reload = false;
	} else {
		--sweep_divider;
	}
}



// ============================================================================
// Triangle Channel
// ============================================================================
void NESAPU::TriangleChannel::clock_timer() {
	if (timer_value == 0) {
		timer_value = timer_period;
		if (length_counter > 0 && linear_counter > 0) {
			sequence_step = (sequence_step + 1) & 31;
		}
	} else {
		--timer_value;
	}
}

void NESAPU::TriangleChannel::clock_linear() {
	if (linear_reload_flag) {
		linear_counter = linear_reload_value;
	} else if (linear_counter > 0) {
		--linear_counter;
	}
	if (!control_flag) {
		linear_reload_flag = false;
	}
}

void NESAPU::TriangleChannel::clock_length() {
	if (!control_flag && length_counter > 0) {
		--length_counter;
	}
}

uint8_t NESAPU::TriangleChannel::output() const {
	if (!enabled || length_counter == 0 || linear_counter == 0 || timer_period < 2) {
		return 0;
	}
	return TRIANGLE_TABLE[sequence_step];
}

// ============================================================================
// Noise Channel
// ============================================================================
void NESAPU::NoiseChannel::clock_timer() {
	if (timer_value == 0) {
		timer_value = timer_period;
		uint8_t tap = mode ? 6 : 1;
		uint16_t feedback = (shift_register & 1) ^ ((shift_register >> tap) & 1);
		shift_register = (shift_register >> 1) | (feedback << 14);
	} else {
		--timer_value;
	}
}

void NESAPU::NoiseChannel::clock_envelope() {
	if (envelope_start) {
		envelope_start = false;
		envelope_decay = 15;
		envelope_divider = volume;
	} else {
		if (envelope_divider == 0) {
			envelope_divider = volume;
			if (envelope_decay > 0) {
				--envelope_decay;
			} else if (length_halt) {
				envelope_decay = 15;
			}
		} else {
			--envelope_divider;
		}
	}
}

void NESAPU::NoiseChannel::clock_length() {
	if (!length_halt && length_counter > 0) {
		--length_counter;
	}
}

uint8_t NESAPU::NoiseChannel::output() const {
	if (!enabled || length_counter == 0 || (shift_register & 1) != 0) {
		return 0;
	}
	return constant_volume ? volume : envelope_decay;
}

// ============================================================================
// NESAPU Node
// ============================================================================
NESAPU::NESAPU() {
	pulse1.is_channel_1 = true;
	pulse2.is_channel_1 = false;
}

void NESAPU::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_audio_player_path", "path"), &NESAPU::set_audio_player_path);
	ClassDB::bind_method(D_METHOD("get_audio_player_path"), &NESAPU::get_audio_player_path);
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "audio_player_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AudioStreamPlayer"), "set_audio_player_path", "get_audio_player_path");
}

void NESAPU::_ready() {
	audio_player = Object::cast_to<AudioStreamPlayer>(get_node_or_null(audio_player_path));
	if (audio_player != nullptr) {
		Ref<AudioStreamGenerator> gen;
		gen.instantiate();
		gen->set_mix_rate(SAMPLE_RATE_HZ);
		gen->set_buffer_length(0.1);
		audio_player->set_stream(gen);
		audio_player->play();
		playback = audio_player->get_stream_playback();
	}
}

void NESAPU::set_audio_player_path(const NodePath &path) {
	audio_player_path = path;
}

NodePath NESAPU::get_audio_player_path() const {
	return audio_player_path;
}

void NESAPU::clock_quarter_frame() {
	pulse1.clock_envelope();
	pulse2.clock_envelope();
	noise.clock_envelope();
	triangle.clock_linear();
}

void NESAPU::clock_half_frame() {
	pulse1.clock_length();
	pulse1.clock_sweep();
	pulse2.clock_length();
	pulse2.clock_sweep();
	triangle.clock_length();
	noise.clock_length();
}

// Replace PulseChannel::output() in src/nes_apu.cpp:
uint8_t NESAPU::PulseChannel::output() const {
	uint16_t change = timer_period >> sweep_shift;
	uint16_t target = sweep_negate
		? (timer_period >= change ? timer_period - change : 0)
		: (timer_period + change);

	if (!enabled || length_counter == 0 || timer_period < 8 || (!sweep_negate && target > 0x7FF)) {
		return 0;
	}
	if (DUTY_TABLE[duty][duty_step] == 0) {
		return 0;
	}
	return constant_volume ? volume : envelope_decay;
}

// Replace NESAPU::mix_output() in src/nes_apu.cpp:
float NESAPU::mix_output() const {
	float p1 = static_cast<float>(pulse1.output());
	float p2 = static_cast<float>(pulse2.output());
	float t = static_cast<float>(triangle.output());
	float n = static_cast<float>(noise.output());

	float pulse_out = (p1 + p2 > 0.0f) ? (95.88f / ((8128.0f / (p1 + p2)) + 100.0f)) : 0.0f;
	float tnd_out = (t + n > 0.0f) ? (159.79f / ((1.0f / ((t / 8227.0f) + (n / 12241.0f))) + 100.0f)) : 0.0f;

	float raw = (pulse_out + tnd_out) * 1.4f;

	// High-pass filter (removes DC offset) + Low-pass filter (removes high-frequency screech)
	float hp_out = raw - hp_filter;
	hp_filter += hp_out * 0.005f;
	lp_filter += (hp_out - lp_filter) * 0.25f;

	return lp_filter;
}



void NESAPU::clock(int cpu_cycles) {
	if (playback.is_null() && audio_player != nullptr && audio_player->is_playing()) {
		playback = audio_player->get_stream_playback();
	}

	for (int i = 0; i < cpu_cycles; ++i) {
		triangle.clock_timer();
		if ((frame_step_cycles & 1) == 0) {
			pulse1.clock_timer();
			pulse2.clock_timer();
			noise.clock_timer();
		}

		++frame_step_cycles;
		if (frame_step_cycles >= 7457) {
			frame_step_cycles = 0;
			if (!frame_counter_mode) {
				clock_quarter_frame();
				if (frame_step == 1 || frame_step == 3) {
					clock_half_frame();
				}
				frame_step = (frame_step + 1) & 3;
			} else {
				if (frame_step != 3) {
					clock_quarter_frame();
				}
				if (frame_step == 1 || frame_step == 4) {
					clock_half_frame();
				}
				frame_step = (frame_step + 1) % 5;
			}
		}

      // In NESAPU::clock():
      sample_accumulator += 1.0;
      if (sample_accumulator >= CYCLES_PER_SAMPLE) {
      	sample_accumulator -= CYCLES_PER_SAMPLE;
      	float s = mix_output();
      	sample_buffer.push_back(Vector2(s, s));
      }
      
      // At the end of NESAPU::clock(int cpu_cycles):
      // At the bottom of NESAPU::clock(int cpu_cycles):
      if (sample_buffer.size() >= 256 && playback.is_valid()) {
      	int available = playback->get_frames_available();
      	if (available > 0) {
      		int count = std::min((int)sample_buffer.size(), available);
      		if (count == sample_buffer.size()) {
      			playback->push_buffer(sample_buffer);
      			sample_buffer.clear();
      		} else {
      			playback->push_buffer(sample_buffer.slice(0, count));
      			sample_buffer = sample_buffer.slice(count);
      		}
      	}
      }
	}
}

void NESAPU::cpu_write_register(int address, int value) {
	uint8_t val = static_cast<uint8_t>(value & 0xFF);
	switch (address & 0xFFFF) {
		// Pulse 1
		case 0x4000:
			pulse1.duty = (val >> 6) & 3;
			pulse1.length_halt = (val & 0x20) != 0;
			pulse1.constant_volume = (val & 0x10) != 0;
			pulse1.volume = val & 0x0F;
			break;
		case 0x4001:
			pulse1.sweep_enabled = (val & 0x80) != 0;
			pulse1.sweep_period = (val >> 4) & 7;
			pulse1.sweep_negate = (val & 0x08) != 0;
			pulse1.sweep_shift = val & 7;
			pulse1.sweep_reload = true;
			break;
		case 0x4002:
			pulse1.timer_period = (pulse1.timer_period & 0x0700) | val;
			break;
		case 0x4003:
			pulse1.timer_period = (pulse1.timer_period & 0x00FF) | ((val & 7) << 8);
			if (pulse1.enabled) {
				pulse1.length_counter = LENGTH_TABLE[(val >> 3) & 0x1F];
			}
			pulse1.duty_step = 0;
			pulse1.envelope_start = true;
			break;

		// Pulse 2
		case 0x4004:
			pulse2.duty = (val >> 6) & 3;
			pulse2.length_halt = (val & 0x20) != 0;
			pulse2.constant_volume = (val & 0x10) != 0;
			pulse2.volume = val & 0x0F;
			break;
		case 0x4005:
			pulse2.sweep_enabled = (val & 0x80) != 0;
			pulse2.sweep_period = (val >> 4) & 7;
			pulse2.sweep_negate = (val & 0x08) != 0;
			pulse2.sweep_shift = val & 7;
			pulse2.sweep_reload = true;
			break;
		case 0x4006:
			pulse2.timer_period = (pulse2.timer_period & 0x0700) | val;
			break;
		case 0x4007:
			pulse2.timer_period = (pulse2.timer_period & 0x00FF) | ((val & 7) << 8);
			if (pulse2.enabled) {
				pulse2.length_counter = LENGTH_TABLE[(val >> 3) & 0x1F];
			}
			pulse2.duty_step = 0;
			pulse2.envelope_start = true;
			break;

		// Triangle
		case 0x4008:
			triangle.control_flag = (val & 0x80) != 0;
			triangle.linear_reload_value = val & 0x7F;
			break;
		case 0x400A:
			triangle.timer_period = (triangle.timer_period & 0x0700) | val;
			break;
		case 0x400B:
			triangle.timer_period = (triangle.timer_period & 0x00FF) | ((val & 7) << 8);
			if (triangle.enabled) {
				triangle.length_counter = LENGTH_TABLE[(val >> 3) & 0x1F];
			}
			triangle.linear_reload_flag = true;
			break;

		// Noise
		case 0x400C:
			noise.length_halt = (val & 0x20) != 0;
			noise.constant_volume = (val & 0x10) != 0;
			noise.volume = val & 0x0F;
			break;
		case 0x400E:
			noise.mode = (val & 0x80) != 0;
			noise.timer_period = NOISE_PERIOD_TABLE[val & 0x0F];
			break;
		case 0x400F:
			if (noise.enabled) {
				noise.length_counter = LENGTH_TABLE[(val >> 3) & 0x1F];
			}
			noise.envelope_start = true;
			break;

		// Status ($4015)
		case 0x4015:
			pulse1.enabled = (val & 0x01) != 0;
			if (!pulse1.enabled) pulse1.length_counter = 0;

			pulse2.enabled = (val & 0x02) != 0;
			if (!pulse2.enabled) pulse2.length_counter = 0;

			triangle.enabled = (val & 0x04) != 0;
			if (!triangle.enabled) triangle.length_counter = 0;

			noise.enabled = (val & 0x08) != 0;
			if (!noise.enabled) noise.length_counter = 0;
			break;

		// Frame Counter ($4017)
		case 0x4017:
			frame_counter_mode = (val & 0x80) != 0;
			frame_step = 0;
			frame_step_cycles = 0;
			if (frame_counter_mode) {
				clock_quarter_frame();
				clock_half_frame();
			}
			break;

		default:
			break;
	}
}

int NESAPU::cpu_read_status() {
	int res = 0;
	if (pulse1.length_counter > 0) res |= 0x01;
	if (pulse2.length_counter > 0) res |= 0x02;
	if (triangle.length_counter > 0) res |= 0x04;
	if (noise.length_counter > 0) res |= 0x08;
	return res;
}

void NESAPU::set_speed_scale(double scale) {
    if (audio_player == nullptr) {
        return;
    }
    if (scale <= 0.01) {
        audio_player->set_stream_paused(true);
    } else {
        audio_player->set_stream_paused(false);
        // Clamp to a safe range so Godot's audio resampler stays happy
        audio_player->set_pitch_scale(std::clamp(static_cast<float>(scale), 0.1f, 4.0f));
    }
}
