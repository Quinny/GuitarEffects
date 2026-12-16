#ifndef ALL_PEDALS_H
#define ALL_PEDALS_H

#include "pedal_registry.h"

// 1. Dynamics & Pitch
#include "pedals/dynamics_pitch/auto_wah_pedal.h"
#include "pedals/dynamics_pitch/compressor_pedal.h"
#include "pedals/dynamics_pitch/pitch_shift_pedal.h"

// 2. Gain & Dirt
#include "pedals/gain/distortion_pedal.h"
#include "pedals/gain/fuzz_pedal.h"
#include "pedals/gain/hard_clip_pedal.h"
#include "pedals/gain/klon.h"
#include "pedals/gain/sawtooth.h"
#include "pedals/gain/sigmoid_pedal.h"
#include "pedals/gain/tanh_pedal.h"
#include "pedals/gain/wave_shaper_pedal.h"

// 3. Modulation
#include "pedals/modulation/flanger_pedal.h"

// 4. Time & Space
#include "pedals/time/delay_pedal.h"
#include "pedals/time/echo_pedal.h"
#include "pedals/time/reverb_pedal.h"
#include "pedals/time/reverse_delay_pedal.h"

// 5. Amp, Cab & Utility
#include "pedals/utility/bandpass_pedal.h"
#include "pedals/utility/boost_pedal.h"
#include "pedals/utility/cab_sim.h"
#include "pedals/utility/looper_pedal.h"
#include "pedals/utility/lowpass_pedal.h"
#include "pedals/utility/wav_looper.h"

#endif /* ALL_PEDALS_H */
