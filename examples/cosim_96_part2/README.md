# VioAVR + VioMATRIXC Co-Simulation Examples — Part 2 (Examples 97–192)

96 additional real-world, closed-loop mixed-signal co-simulation examples combining compiled ATmega328P firmware (`avr-gcc -O2 -Wall -Wextra`, 0 warnings) with VioMATRIXC (`ngspice-45+` with XSPICE `d_cosim` and `avr_adc_bridge`). Together with Part 1 (`examples/cosim_96/`, Examples 01–96), the suite contains **192 verified end-to-end co-simulation examples**.

## Running Any Example
```bash
cd <NN>_<slug>
make        # compiles firmware.c -> firmware.elf -> firmware.hex
make sim    # runs closed-loop SPICE + AVR co-simulation
```

## Batch 1 (97–104): Advanced Power Electronics
| # | Directory | Description |
|---|---|---|
| 97 | [`97_llc_resonant_half_bridge_12v`](97_llc_resonant_half_bridge_12v/) | Example 97: LLC Resonant Half-Bridge DC-DC Converter (48V to 12V) with Variable-Frequency PFM Regulation |
| 98 | [`98_zeta_buck_boost_regulator`](98_zeta_buck_boost_regulator/) | 98: ZETA Non-Inverting Buck-Boost Converter (9V/18V -> 12.0V) |
| 99 | [`99_charge_pump_voltage_doubler`](99_charge_pump_voltage_doubler/) | 99 — Closed-Loop Switched-Capacitor Charge-Pump Voltage Doubler (5 V to 8.5 V) |
| 100 | [`100_charge_pump_neg_inverter`](100_charge_pump_neg_inverter/) | 100: Switched-Capacitor Negative Rail Charge Pump (+5V to -4.0V) |
| 101 | [`101_two_phase_interleaved_boost`](101_two_phase_interleaved_boost/) | 101 — Two-Phase 180°-Interleaved Boost Converter (12V → 24V @ 2A) |
| 102 | [`102_active_clamp_flyback_12v`](102_active_clamp_flyback_12v/) | Example 102: Active-Clamp Flyback Converter (24V to 12V) |
| 103 | [`103_synchronous_boost_12v_24v`](103_synchronous_boost_12v_24v/) | Example 103: High-Efficiency Synchronous Boost Converter (12V to 24V) |
| 104 | [`104_bidirectional_buck_boost_bus`](104_bidirectional_buck_boost_bus/) | Example 104: Bidirectional DC Microgrid Half-Bridge Converter (24V Bus <-> 12V Battery Storage) |

## Batch 2 (105–112): Grid-Tie, Microgrid, Renewables & Power Quality
| # | Directory | Description |
|---|---|---|
| 105 | [`105_single_phase_pll_grid_sync`](105_single_phase_pll_grid_sync/) | Example 105: Single-Phase Software PLL Grid Synchronizer (50 Hz) |
| 106 | [`106_wind_turbine_rectifier_dump`](106_wind_turbine_rectifier_dump/) | 106: Small Wind Turbine 3-Phase Rectifier & PWM Dump-Load Overvoltage Brake |
| 107 | [`107_solar_battery_hybrid_arbiter`](107_solar_battery_hybrid_arbiter/) | 107 — Solar-Battery-Grid Hybrid Power Arbiter (Seamless 12 V DC Bus) |
| 108 | [`108_automatic_transfer_switch_ats`](108_automatic_transfer_switch_ats/) | 108: Automatic Transfer Switch (ATS) Break-Before-Make Controller |
| 109 | [`109_active_harmonic_shunt_filter`](109_active_harmonic_shunt_filter/) | 109 — Shunt Active Power Filter (3rd-Harmonic Current Canceller) |
| 110 | [`110_reactive_power_cap_bank_ctrl`](110_reactive_power_cap_bank_ctrl/) | Example 110: Automatic Power-Factor Correction (APFC) 3-Step Capacitor Bank Controller |
| 111 | [`111_ac_voltage_sag_dvr_booster`](111_ac_voltage_sag_dvr_booster/) | Example 111: Dynamic Voltage Restorer (DVR) Series AC Sag Compensator |
| 112 | [`112_smart_energy_meter_watt_hr`](112_smart_energy_meter_watt_hr/) | Example 112: Smart Digital Energy Meter (Real-Time Instantaneous Power & Wh Pulse Integrator) |

## Batch 3 (113–120): Precision Lab Instruments & Test Equipment
| # | Directory | Description |
|---|---|---|
| 113 | [`113_bench_cv_cc_lab_psu`](113_bench_cv_cc_lab_psu/) | Example 113: Programmable Bench Lab Power Supply (12.0V CV / 1.0A CC Auto-Crossover) |
| 114 | [`114_curve_tracer_diode_iv`](114_curve_tracer_diode_iv/) | 114: Automated Semiconductor Curve Tracer (Diode I-V Sweep & Knee Voltage Extractor) |
| 115 | [`115_digital_lcr_capacitance_meter`](115_digital_lcr_capacitance_meter/) | 115 — Digital Capacitance Meter (RC Time-Constant Timer & Readout) |
| 116 | [`116_esr_capacitor_health_tester`](116_esr_capacitor_health_tester/) | 116: In-Circuit Electrolytic Capacitor ESR Health Tester |
| 117 | [`117_programmable_gain_amp_pga`](117_programmable_gain_amp_pga/) | 117 — Auto-Ranging Programmable Gain Amplifier (PGA 1x / 4x / 16x) |
| 118 | [`118_peak_detector_sample_hold`](118_peak_detector_sample_hold/) | Example 118: Controlled Analog Peak-and-Hold Capture Circuit |
| 119 | [`119_frequency_counter_gate_timer`](119_frequency_counter_gate_timer/) | Example 119: Precision Reciprocal Digital Frequency Counter |
| 120 | [`120_arbitrary_wave_triangle_saw`](120_arbitrary_wave_triangle_saw/) | Example 120: DDS Function Generator (Mode-Switched Sine, Triangle & Sawtooth via 6-Bit R-2R Ladder) |

## Batch 4 (121–128): Robotics, Drones, Servos & Actuators
| # | Directory | Description |
|---|---|---|
| 121 | [`121_quadcopter_esc_throttle_mix`](121_quadcopter_esc_throttle_mix/) | Example 121: Quadcopter Pitch-Axis Dual-Motor Thrust Mixer & Attitude Stabilizer |
| 122 | [`122_inverted_pendulum_lqr_cart`](122_inverted_pendulum_lqr_cart/) | 122: Inverted Pendulum Cart-Pole Digital PD/LQR Upright Stabilizer |
| 123 | [`123_magnetic_levitation_pid`](123_magnetic_levitation_pid/) | 123 — Electromagnetic Levitation (MagLev) Steel-Ball Suspension PID Controller |
| 124 | [`124_robotic_gripper_force_ctrl`](124_robotic_gripper_force_ctrl/) | 124: Robotic Prosthetic Gripper Adaptive Force-Feedback Controller |
| 125 | [`125_dual_axis_solar_tracker`](125_dual_axis_solar_tracker/) | 125 — Closed-Loop Solar Azimuth Tracker (Dual-LDR Differential Bridge) |
| 126 | [`126_pan_tilt_gimbal_stabilizer`](126_pan_tilt_gimbal_stabilizer/) | Example 126: Camera Gimbal Active Roll Stabilizer |
| 127 | [`127_voice_coil_linear_actuator`](127_voice_coil_linear_actuator/) | Example 127: Precision Voice-Coil Linear Actuator Position Servo |
| 128 | [`128_piezo_nanopositioner_stage`](128_piezo_nanopositioner_stage/) | Example 128: High-Voltage Piezo Nanopositioner Stage (0–60V Boost Driver + Strain-Gauge Feedback) |

## Batch 5 (129–136): Smart Home, IoT, HVAC & Building Automation
| # | Directory | Description |
|---|---|---|
| 129 | [`129_smart_blinds_sun_position`](129_smart_blinds_sun_position/) | Example 129: Smart Motorized Window Blinds Controller |
| 130 | [`130_hvac_damper_zone_actuator`](130_hvac_damper_zone_actuator/) | 130: HVAC Multi-Zone Motorized Air Damper Servo & Room Temperature Regulator |
| 131 | [`131_ultrasonic_humidifier_mist`](131_ultrasonic_humidifier_mist/) | 131 — Ultrasonic Piezo Mist Humidifier Resonant Driver & Dry-Tank Auto-Shutoff |
| 132 | [`132_air_purifier_pm25_fan_ctrl`](132_air_purifier_pm25_fan_ctrl/) | 132: Smart HEPA Air Purifier (PM2.5 Sensor & Auto-Turbo Fan Controller) |
| 133 | [`133_smart_irrigation_soil_valve`](133_smart_irrigation_soil_valve/) | 133 — Smart Irrigation Solenoid Valve Controller (Peak-and-Hold) |
| 134 | [`134_smoke_photoelectric_alarm`](134_smoke_photoelectric_alarm/) | Example 134: Photoelectric Smoke Detector (Pulsed IR + 3.2 kHz Piezo Horn) |
| 135 | [`135_pir_motion_led_floodlight`](135_pir_motion_led_floodlight/) | Example 135: PIR Motion-Activated Soft-Fade LED Floodlight |
| 136 | [`136_smart_door_lock_solenoid`](136_smart_door_lock_solenoid/) | Example 136: Smart Biometric Door Deadbolt Solenoid Driver (Jam-Current Protection + Auto-Relock) |

## Batch 6 (137–144): Communications, Modems, Fieldbus & Signal Processing
| # | Directory | Description |
|---|---|---|
| 137 | [`137_rs485_half_duplex_txrx`](137_rs485_half_duplex_txrx/) | Example 137: RS-485 Half-Duplex Differential Bus Transceiver |
| 138 | [`138_can_bus_physical_arbitration`](138_can_bus_physical_arbitration/) | 138: CAN Bus Physical-Layer Wired-AND Arbitration & Contention Detector |
| 139 | [`139_manchester_encoder_line_drv`](139_manchester_encoder_line_drv/) | 139 — DC-Balanced Manchester Line Encoder & AC-Coupled Channel Decoder |
| 140 | [`140_ask_ook_rf_envelope_txrx`](140_ask_ook_rf_envelope_txrx/) | 140: OOK / ASK RF Carrier Transmitter & Diode Envelope Receiver |
| 141 | [`141_bpsk_phase_modulator_demod`](141_bpsk_phase_modulator_demod/) | 141 — BPSK Phase-Reversal Modulator & Coherent Demodulator |
| 142 | [`142_powerline_plc_carrier_tx`](142_powerline_plc_carrier_tx/) | Example 142: Power-Line Communication (PLC) 50 kHz Carrier Coupler |
| 143 | [`143_digital_fir_lowpass_filter`](143_digital_fir_lowpass_filter/) | Example 143: Real-Time 8-Tap Digital FIR Low-Pass Noise Filter |
| 144 | [`144_digital_iir_bandpass_tone`](144_digital_iir_bandpass_tone/) | Example 144: Digital Goertzel / IIR Bandpass Tone Detector (1.0 kHz Signal Discrimination) |

## Batch 7 (145–152): Automotive Body, EV, BMS & ADAS
| # | Directory | Description |
|---|---|---|
| 145 | [`145_ev_precharge_contactor_ctrl`](145_ev_precharge_contactor_ctrl/) | Example 145: EV High-Voltage Battery Precharge & Main Contactor Sequencer |
| 146 | [`146_ev_j1772_pilot_pwm_evse`](146_ev_j1772_pilot_pwm_evse/) | 146: SAE J1772 EVSE Control Pilot 1 kHz PWM & Vehicle State A/B/C Handshake |
| 147 | [`147_automotive_wiper_intermittent`](147_automotive_wiper_intermittent/) | 147 — Automotive Rain-Sensing Windshield Wiper & Auto-Park Controller |
| 148 | [`148_seat_heater_ntc_pwm_ctrl`](148_seat_heater_ntc_pwm_ctrl/) | 148: Automotive 12V Heated Seat Carbon-Mat PWM Controller |
| 149 | [`149_headlight_auto_leveling_act`](149_headlight_auto_leveling_act/) | 149 — Automotive Dynamic Headlight Auto-Leveling Actuator |
| 150 | [`150_tpms_pressure_bridge_alert`](150_tpms_pressure_bridge_alert/) | Example 150: TPMS MEMS Wheatstone Bridge & Rapid-Leak Warning |
| 151 | [`151_automotive_load_dump_clamp`](151_automotive_load_dump_clamp/) | Example 151: ISO 7637-2 Automotive Load-Dump Surge Protector |
| 152 | [`152_ev_cell_isolation_monitor`](152_ev_cell_isolation_monitor/) | Example 152: EV HV Battery Insulation Monitoring Device (IMD) Chassis-Leakage Detector |

## Batch 8 (153–160): Biomedical, Lab-on-Chip & Healthcare Devices
| # | Directory | Description |
|---|---|---|
| 153 | [`153_emg_muscle_envelope_prosthetic`](153_emg_muscle_envelope_prosthetic/) | Example 153: Myoelectric EMG Prosthetic Hand Controller |
| 154 | [`154_syringe_infusion_pump_ctrl`](154_syringe_infusion_pump_ctrl/) | 154: Medical Syringe Infusion Pump Controller (Constant Flow-Rate + Occlusion Shutoff) |
| 155 | [`155_pcr_thermal_cycler_3step`](155_pcr_thermal_cycler_3step/) | 155 — DNA PCR 3-Stage Thermal Cycler (Denature → Anneal → Extend) |
| 156 | [`156_glucometer_potentiostat_tia`](156_glucometer_potentiostat_tia/) | 156: Electrochemical Blood Glucometer Potentiostat & TIA Reader |
| 157 | [`157_hearing_aid_multiband_agc`](157_hearing_aid_multiband_agc/) | 157 — Digital Hearing Aid Automatic Gain Control (Soft-Knee AGC) |
| 158 | [`158_cpap_blower_pressure_pid`](158_cpap_blower_pressure_pid/) | Example 158: BiPAP / CPAP Respiratory Blower Pressure PI Controller |
| 159 | [`159_defibrillator_hv_cap_charge`](159_defibrillator_hv_cap_charge/) | Example 159: AED Defibrillator High-Voltage Capacitor Flyback Charger |
| 160 | [`160_ultrasound_pulser_hv_tx`](160_ultrasound_pulser_hv_tx/) | Example 160: Medical Diagnostic Ultrasound Bipolar HV Pulser & Echo Time-of-Flight Receiver |

## Batch 9 (161–168): Industrial Drives, Welding, Plating & Process Control
| # | Directory | Description |
|---|---|---|
| 161 | [`161_arc_welder_cc_droop_ctrl`](161_arc_welder_cc_droop_ctrl/) | Example 161: Inverter DC Arc Welder Constant-Current Droop & Anti-Stick Controller |
| 162 | [`162_electroplating_pulse_rectifier`](162_electroplating_pulse_rectifier/) | 162: Pulse-Reverse Electroplating Bath Current Controller |
| 163 | [`163_vibratory_feeder_bowl_ctrl`](163_vibratory_feeder_bowl_ctrl/) | 163 — Industrial Vibratory Parts Feeder Bowl (100 Hz Amplitude Regulator) |
| 164 | [`164_ph_electrode_buffer_dosing`](164_ph_electrode_buffer_dosing/) | 164: Industrial Chemical Tank pH Neutralizer |
| 165 | [`165_ultrasonic_cleaner_40khz_drv`](165_ultrasonic_cleaner_40khz_drv/) | 165 — 40 kHz Ultrasonic Cleaner Auto-Resonance Driver |
| 166 | [`166_stepper_closed_loop_encoder`](166_stepper_closed_loop_encoder/) | Example 166: Closed-Loop Bipolar Stepper Motor Servo with Stall Detection |
| 167 | [`167_industrial_brake_chopper`](167_industrial_brake_chopper/) | Example 167: VFD DC-Link Dynamic Braking Chopper |
| 168 | [`168_pneumatic_pressure_regulator`](168_pneumatic_pressure_regulator/) | Example 168: Electro-Pneumatic Proportional Pressure Regulator (Fill/Exhaust Dual Solenoid Valves) |

## Batch 10 (169–176): Audio Synthesis, Acoustics & Music Electronics
| # | Directory | Description |
|---|---|---|
| 169 | [`169_analog_synth_vco_vca_adsr`](169_analog_synth_vco_vca_adsr/) | Example 169: Analog Synthesizer ADSR Envelope Generator (VCO/VCA Voice) |
| 170 | [`170_guitar_overdrive_soft_clip`](170_guitar_overdrive_soft_clip/) | 170: Digitally Controlled Guitar Overdrive Pedal (Diode Soft Clipper) |
| 171 | [`171_digital_wah_bandpass_sweep`](171_digital_wah_bandpass_sweep/) | 171 — Auto-Wah Guitar Effect Pedal (Swept Resonant Bandpass Filter) |
| 172 | [`172_audio_crossover_2way_active`](172_audio_crossover_2way_active/) | 172: 2-Way Active Bi-Amp Audio Crossover & Thermal Limiter |
| 173 | [`173_noise_gate_audio_squelch`](173_noise_gate_audio_squelch/) | 173 — Studio Audio Noise Gate & Squelch |
| 174 | [`174_active_noise_canceller_inv`](174_active_noise_canceller_inv/) | Example 174: Active Noise Cancellation (ANC) Feedforward Anti-Noise Inverter |
| 175 | [`175_metronome_click_accent_gen`](175_metronome_click_accent_gen/) | Example 175: Digital Precision Metronome (4/4 Downbeat Accent & Woodblock Click) |
| 176 | [`176_guitar_tuner_zero_cross`](176_guitar_tuner_zero_cross/) | Example 176: Chromatic Guitar Tuner (Zero-Crossing Pitch Detector) |

## Batch 11 (177–184): Aerospace, Space Power, Telecom & Defense
| # | Directory | Description |
|---|---|---|
| 177 | [`177_cubesat_eps_solar_bcr`](177_cubesat_eps_solar_bcr/) | Example 177: CubeSat EPS Solar Battery Charge Regulator & Eclipse Shedding |
| 178 | [`178_cubesat_magnetorquer_hbridge`](178_cubesat_magnetorquer_hbridge/) | 178: CubeSat B-Dot Detumbling Magnetorquer H-Bridge Controller |
| 179 | [`179_telecom_48v_poe_pd_class`](179_telecom_48v_poe_pd_class/) | 179 — IEEE 802.3af PoE Powered-Device (PD) Detection, Classification & Hot-Swap Switch |
| 180 | [`180_avionics_dual_bus_oring`](180_avionics_dual_bus_oring/) | Example 180: Aerospace Dual-Redundant 28V Avionics Bus OR-ing & Fault Isolator |
| 181 | [`181_avionics_28v_hold_up_bank`](181_avionics_28v_hold_up_bank/) | 181 — MIL-STD-704 Avionics 28V Bus Hold-Up Capacitor Bank |
| 182 | [`182_reaction_wheel_momentum_ctrl`](182_reaction_wheel_momentum_ctrl/) | Example 182: Spacecraft Attitude Reaction Wheel Speed Servo |
| 183 | [`183_rf_pa_envelope_tracking_psu`](183_rf_pa_envelope_tracking_psu/) | Example 183: RF PA Envelope-Tracking (ET) Dynamic Buck Supply Modulator |
| 184 | [`184_redundant_triple_voter_tmr`](184_redundant_triple_voter_tmr/) | Example 184: Flight-Critical Triple Modular Redundancy (TMR) Analog Sensor Voter |

## Batch 12 (185–192): Consumer, Energy Storage & Specialized Electronics
| # | Directory | Description |
|---|---|---|
| 185 | [`185_wireless_qi_rx_sync_rect`](185_wireless_qi_rx_sync_rect/) | Example 185: Qi Wireless Power Receiver (100 kHz Coupled Coil + 5.0V Buck) |
| 186 | [`186_usb_c_vbus_discharge_switch`](186_usb_c_vbus_discharge_switch/) | 186: USB-C PD Fast-Role VBUS Active Bleed-Discharge & Safe 5V Detach Controller |
| 187 | [`187_induction_cooktop_pan_detect`](187_induction_cooktop_pan_detect/) | 187 — Induction Cooktop Quasi-Resonant Coil Driver & Ferromagnetic Pan-Presence Detector |
| 188 | [`188_smart_thermoelectric_fridge`](188_smart_thermoelectric_fridge/) | Example 188: Smart Thermoelectric (Peltier) Mini-Fridge Controller |
| 189 | [`189_laser_diode_apc_photodiode`](189_laser_diode_apc_photodiode/) | 189 — Laser Diode Automatic Power Control (APC) Driver |
| 190 | [`190_electrochromic_smart_glass`](190_electrochromic_smart_glass/) | Example 190: Electrochromic Smart-Tint Window Driver |
| 191 | [`191_supercap_active_balancing_2s`](191_supercap_active_balancing_2s/) | Example 191: 2-Series Supercapacitor Stack Active Inductive Balancer |
| 192 | [`192_solar_street_lamp_dusk_dawn`](192_solar_street_lamp_dusk_dawn/) | Example 192: Autonomous Solar Street Lamp (Dusk-to-Dawn + Two-Stage Dimming CC LED Driver) |
