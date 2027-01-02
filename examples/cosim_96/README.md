# VioAVR + VioMATRIXC 96 Real-World Co-Simulation Examples

A comprehensive suite of **96 real-world, closed-loop mixed-signal co-simulation examples** pairing compiled ATmega328P firmware (`avr-gcc -mmcu=atmega328p -O2 -Wall -Wextra`, 0 warnings) running in **VioAVR** (`libavr_cosim.so` + `avr_adc_bridge.cm`) with full analog/power-electronics SPICE circuits in **VioMATRIXC** (`ngspice-45+`).

Each folder contains `firmware.c`, `firmware.elf`, `firmware.hex`, `circuit.cir`, `.spiceinit`, `Makefile`, and `README.md`.

## Running Any Example
```bash
cd 01_sync_buck_pi_5v
make all   # compiles firmware.c -> firmware.elf -> firmware.hex
make sim   # runs VioMATRIXC ngspice -b circuit.cir
```

## Batch 1 (01–08): DC-DC Switched-Mode Power Supplies

| # | Folder | Description | `firmware.hex` |
|---:|---|---|---:|
| 01 | [`01_sync_buck_pi_5v`](./01_sync_buck_pi_5v/) | 01 — 24V→5.0V Synchronous Buck Converter (Digital PI Control & Soft-Start) | 1949 B |
| 02 | [`02_boost_converter_12v_24v`](./02_boost_converter_12v_24v/) | 02: 12V→24V Closed-Loop Boost Converter with Current Limiting | 1883 B |
| 03 | [`03_inverting_buck_boost_neg12v`](./03_inverting_buck_boost_neg12v/) | 03: +12V to -12V Inverting Buck-Boost Converter | 1351 B |
| 04 | [`04_sepic_regulator_12v`](./04_sepic_regulator_12v/) | 04 — 9–18V → 12V SEPIC Wide-Input Automotive Regulator | 1269 B |
| 05 | [`05_cuk_converter_low_ripple`](./05_cuk_converter_low_ripple/) | 05: 12V → -5V Low-Ripple Ćuk Converter with Digital PI Control | 1163 B |
| 06 | [`06_two_phase_interleaved_buck`](./06_two_phase_interleaved_buck/) | 06: 12V → 3.3V Two-Phase 180° Interleaved Buck Converter | 1699 B |
| 07 | [`07_flyback_isolated_5v`](./07_flyback_isolated_5v/) | 07: 24V → 5.0V Isolated Flyback Converter with RCD Snubber & Regulation | 1220 B |
| 08 | [`08_forward_converter_12v`](./08_forward_converter_12v/) | 08: 48V→12V Telecom Forward Converter with Demagnetization Reset Winding | 1494 B |

## Batch 2 (09–16): Inverters, Rectifiers & Active PFC

| # | Folder | Description | `firmware.hex` |
|---:|---|---|---:|
| 09 | [`09_full_bridge_spwm_inverter`](./09_full_bridge_spwm_inverter/) | 09: 24V DC→50Hz Full-Bridge SPWM Inverter | 3249 B |
| 10 | [`10_half_bridge_inverter`](./10_half_bridge_inverter/) | 10 — ±15V Split-Rail Half-Bridge Sinusoidal Inverter with Dead-Time | 2587 B |
| 11 | [`11_three_phase_svpwm_inverter`](./11_three_phase_svpwm_inverter/) | 11 — 24V DC Three-Phase 6-Switch SVPWM Inverter | 1453 B |
| 12 | [`12_active_boost_pfc`](./12_active_boost_pfc/) | 12: AC-DC Active Boost Power Factor Correction (PFC) Pre-Regulator | 3270 B |
| 13 | [`13_phase_shift_full_bridge_zvs`](./13_phase_shift_full_bridge_zvs/) | 13: 48V to 12V Phase-Shifted Full-Bridge (PSFB) ZVS Converter | 1535 B |
| 14 | [`14_dual_active_bridge_dcdc`](./14_dual_active_bridge_dcdc/) | 14 — 48V↔12V Bidirectional Dual Active Bridge (DAB) DC-DC Converter | 1597 B |
| 15 | [`15_ac_triac_phase_dimmer`](./15_ac_triac_phase_dimmer/) | 15: 120Vrms / 60Hz Zero-Cross Detected Phase-Angle AC TRIAC Dimmer | 2006 B |
| 16 | [`16_active_rectifier_sync_bridge`](./16_active_rectifier_sync_bridge/) | 16: Active Synchronous Full-Bridge Rectifier with Zero-Cross Drive | 799 B |

## Batch 3 (17–24): Motor Drives & Motion Control

| # | Folder | Description | `firmware.hex` |
|---:|---|---|---:|
| 17 | [`17_brushed_dc_hbridge_speed_pi`](./17_brushed_dc_hbridge_speed_pi/) | 17 — Brushed DC Motor H-Bridge Speed Controller (Tachometer PI) | 1384 B |
| 18 | [`18_dc_motor_four_quadrant_regen`](./18_dc_motor_four_quadrant_regen/) | 18: 4-Quadrant Brushed DC Motor Drive with Regenerative Braking | 1380 B |
| 19 | [`19_bldc_six_step_commutation`](./19_bldc_six_step_commutation/) | 19: 3-Phase BLDC Motor Six-Step Trapezoidal Commutation Drive | 840 B |
| 20 | [`20_bipolar_stepper_microstep`](./20_bipolar_stepper_microstep/) | 20 — Bipolar Stepper Motor Dual-H-Bridge Sine/Cosine Microstepping Drive | 1490 B |
| 21 | [`21_unipolar_stepper_halfstep`](./21_unipolar_stepper_halfstep/) | 21: Unipolar 4-Phase Stepper Motor Half-Step Chopper Drive | 1081 B |
| 22 | [`22_rc_servo_closed_loop_pos`](./22_rc_servo_closed_loop_pos/) | 22: Analog RC Servo Closed-Loop Position Controller | 1891 B |
| 23 | [`23_dc_motor_current_torque_loop`](./23_dc_motor_current_torque_loop/) | 23: DC Motor Current / Torque Control Loop with Low-Side Shunt Sensing | 1212 B |
| 24 | [`24_cooling_fan_pwm_tach`](./24_cooling_fan_pwm_tach/) | 24: 12V 4-Wire PC/Server Cooling Fan Thermal PWM + Tachometer Controller | 1539 B |

## Batch 4 (25–32): Battery, Charging & Energy Harvesting

| # | Folder | Description | `firmware.hex` |
|---:|---|---|---:|
| 25 | [`25_liion_cc_cv_charger`](./25_liion_cc_cv_charger/) | 25 — 1S Li-Ion 4.2V Buck CC/CV Battery Charger with Pre-Charge | 1858 B |
| 26 | [`26_lead_acid_3stage_charger`](./26_lead_acid_3stage_charger/) | 26: 12V Lead-Acid 3-Stage Bulk/Absorption/Float Charger | 1617 B |
| 27 | [`27_solar_mppt_perturb_observe`](./27_solar_mppt_perturb_observe/) | 27: Solar PV Panel Buck MPPT Controller (Perturb & Observe) | 1363 B |
| 28 | [`28_solar_mppt_inc_conductance`](./28_solar_mppt_inc_conductance/) | 28 — Solar PV Boost MPPT Controller (Incremental Conductance) | 2034 B |
| 29 | [`29_bms_passive_cell_balancer`](./29_bms_passive_cell_balancer/) | 29: 4-Cell Li-Ion BMS Passive Bleed Cell Balancer & OVP/UVP | 1028 B |
| 30 | [`30_bms_active_inductive_balancer`](./30_bms_active_inductive_balancer/) | 30: 2-Cell Active Inductive Charge-Shuttle Battery Balancer | 1126 B |
| 31 | [`31_supercap_backup_ups`](./31_supercap_backup_ups/) | 31: 5V Supercapacitor Backup UPS with Automatic Switchover & Boost | 1498 B |
| 32 | [`32_usb_pd_buck_boost_sink`](./32_usb_pd_buck_boost_sink/) | 32: Programmable 5V / 9V / 12V USB-PD Variable Output Buck Power Stage | 2763 B |

## Batch 5 (33–40): Power Protection & Smart Switching

| # | Folder | Description | `firmware.hex` |
|---:|---|---|---:|
| 33 | [`33_efuse_hot_swap_controller`](./33_efuse_hot_swap_controller/) | 33 — 12V Smart eFuse / Hot-Swap Controller | 1290 B |
| 34 | [`34_ideal_diode_oring_controller`](./34_ideal_diode_oring_controller/) | 34: Dual-Rail 12V Active Ideal-Diode OR-ing Redundant Power Switch | 999 B |
| 35 | [`35_multi_rail_power_sequencer`](./35_multi_rail_power_sequencer/) | 35: 3-Rail FPGA/SoC Power-Up Sequencer (3.3V→1.8V→1.0V) | 1220 B |
| 36 | [`36_overvoltage_crowbar_protector`](./36_overvoltage_crowbar_protector/) | 36 — Fast Overvoltage Crowbar & Series Disconnect Protection Circuit | 582 B |
| 37 | [`37_programmable_electronic_load`](./37_programmable_electronic_load/) | 37: Closed-Loop Constant-Current (CC) Programmable Electronic Load | 1294 B |
| 38 | [`38_inrush_soft_start_relay`](./38_inrush_soft_start_relay/) | 38: DC Bus Pre-Charge Resistor & Bypass Relay Soft-Start Controller | 713 B |
| 39 | [`39_ground_fault_rcd_detector`](./39_ground_fault_rcd_detector/) | 39: Differential Current Ground-Fault (GFCI / RCD) Trip Detector | 631 B |
| 40 | [`40_brownout_watchdog_supervisor`](./40_brownout_watchdog_supervisor/) | 40: Window Voltage Supervisor with Hysteresis Brownout & Reset Holdoff | 1442 B |

## Batch 6 (41–48): Lighting, LED Drivers & Display Power

| # | Folder | Description | `firmware.hex` |
|---:|---|---|---:|
| 41 | [`41_buck_constant_current_led`](./41_buck_constant_current_led/) | 41 — Closed-Loop Buck Constant-Current High-Power LED Driver | 1392 B |
| 42 | [`42_boost_led_string_driver`](./42_boost_led_string_driver/) | 42: Boost Constant-Current LED Backlight String Driver (12V→24V @ 100mA) | 1449 B |
| 43 | [`43_rgb_led_color_mixer`](./43_rgb_led_color_mixer/) | 43: 3-Channel Gamma-Corrected RGB LED Color Mixer | 2112 B |
| 44 | [`44_dali_logarithmic_dimmer`](./44_dali_logarithmic_dimmer/) | 44 — IEC 62386 DALI-Curve Logarithmic LED Dimmer | 1200 B |
| 45 | [`45_automotive_drl_turn_driver`](./45_automotive_drl_turn_driver/) | 45: Automotive DRL / Turn-Signal Dual-Mode LED Driver with Open-Load Detection | 1122 B |
| 46 | [`46_camera_flash_cap_charger`](./46_camera_flash_cap_charger/) | Example 46: High-Voltage Photoflash Capacitor Flyback Charger (3.7V to 150V) | 942 B |
| 47 | [`47_oled_boost_bias_supply`](./47_oled_boost_bias_supply/) | 47: Dual-Rail OLED Display Bias Supply (+12V ELVDD & -5V ELVSS) Controller | 1756 B |
| 48 | [`48_ambient_light_auto_backlight`](./48_ambient_light_auto_backlight/) | 48: Photodiode Ambient-Light Sensor (ALS) Automatic Display Backlight Controller | 1503 B |

## Batch 7 (49–56): Thermal Control, HVAC & Appliances

| # | Folder | Description | `firmware.hex` |
|---:|---|---|---:|
| 49 | [`49_pid_soldering_iron_heater`](./49_pid_soldering_iron_heater/) | 49 — Closed-Loop PID Soldering Iron Heater | 1359 B |
| 50 | [`50_peltier_tec_hbridge_cooler`](./50_peltier_tec_hbridge_cooler/) | 50: Bidirectional H-Bridge Peltier TEC Temperature Controller | 1318 B |
| 51 | [`51_ntc_thermostat_hysteresis`](./51_ntc_thermostat_hysteresis/) | 51: NTC Thermistor Bang-Bang Thermostat with Hysteresis | 631 B |
| 52 | [`52_reflow_oven_profile_ctrl`](./52_reflow_oven_profile_ctrl/) | 52 — SMD Solder Reflow Oven Multi-Stage Profile Controller | 2263 B |
| 53 | [`53_induction_heater_half_bridge`](./53_induction_heater_half_bridge/) | 53: Series-Resonant Half-Bridge Induction Heater (50 kHz) | 975 B |
| 54 | [`54_smart_kettle_boil_detect`](./54_smart_kettle_boil_detect/) | 54: Smart Electric Kettle with Boil Plateau Detection | 856 B |
| 55 | [`55_incubator_dual_heat_fan`](./55_incubator_dual_heat_fan/) | 55: Precision Egg/Lab Incubator Dual-Actuator Controller | 1179 B |
| 56 | [`56_freeze_protection_heat_tape`](./56_freeze_protection_heat_tape/) | 56: Pipe Freeze-Protection Heat-Tape Controller with Broken-Sensor Failsafe | 885 B |

## Batch 8 (57–64): Analog Instrumentation, Sensors & Signal Conditioning

| # | Folder | Description | `firmware.hex` |
|---:|---|---|---:|
| 57 | [`57_wheatstone_load_cell_amp`](./57_wheatstone_load_cell_amp/) | 57 — Wheatstone Bridge Load-Cell Instrumentation Amp & Digital Scale | 1891 B |
| 58 | [`58_rtd_pt100_bridge_linearizer`](./58_rtd_pt100_bridge_linearizer/) | 58: PT100 RTD Bridge with Callendar-Van Dusen Linearization | 1155 B |
| 59 | [`59_ultrasonic_rangefinder_txrx`](./59_ultrasonic_rangefinder_txrx/) | Example 59: 40 kHz Ultrasonic Time-of-Flight (ToF) Rangefinder | 1760 B |
| 60 | [`60_capacitive_touch_rc_sensor`](./60_capacitive_touch_rc_sensor/) | 60 — RC Charge-Time Capacitive Touch Button Sensor | 643 B |
| 61 | [`61_inductive_metal_detector`](./61_inductive_metal_detector/) | 61: Pulse-Induction (PI) Metal Detector with Eddy-Current Decay Sampling | 754 B |
| 62 | [`62_lock_in_amplifier_demod`](./62_lock_in_amplifier_demod/) | 62: Synchronous Lock-In Amplifier Demodulator | 2030 B |
| 63 | [`63_auto_ranging_ohmmeter`](./63_auto_ranging_ohmmeter/) | 63: 3-Range Auto-Ranging Digital Ohmmeter | 807 B |
| 64 | [`64_rms_ac_voltmeter_sampler`](./64_rms_ac_voltmeter_sampler/) | 64: True-RMS AC Voltmeter with Mid-Rail Biasing & Digital Square-Mean-Root | 2358 B |

## Batch 9 (65–72): Audio, Class-D Amplifiers & Waveform Synthesis

| # | Folder | Description | `firmware.hex` |
|---:|---|---|---:|
| 65 | [`65_class_d_audio_amplifier`](./65_class_d_audio_amplifier/) | 65 — Digital Class-D Full-Bridge Audio Amplifier | 848 B |
| 66 | [`66_dds_sine_r2r_dac`](./66_dds_sine_r2r_dac/) | 66: DDS Sine Function Generator with 6-Bit R-2R Ladder DAC & Filter | 1229 B |
| 67 | [`67_dual_tone_dtmf_generator`](./67_dual_tone_dtmf_generator/) | Example 67: Dual-Tone Multi-Frequency (DTMF) Generator | 1216 B |
| 68 | [`68_audio_agc_compressor`](./68_audio_agc_compressor/) | 68 — Closed-Loop Audio AGC / Dynamic Range Compressor | 1163 B |
| 69 | [`69_piezo_buzzer_resonant_drv`](./69_piezo_buzzer_resonant_drv/) | 69: BTL H-Bridge Resonant Piezo Transducer Alarm Driver (4 kHz) | 672 B |
| 70 | [`70_active_notch_filter_tuner`](./70_active_notch_filter_tuner/) | 70: Digitally Switched 500 Hz Notch Filter Hum Suppressor | 492 B |
| 71 | [`71_guitar_tremolo_vca_lfo`](./71_guitar_tremolo_vca_lfo/) | 71: Guitar Tremolo Effect Pedal (Digital LFO + Analog VCA) | 1126 B |
| 72 | [`72_vu_meter_peak_hold_bar`](./72_vu_meter_peak_hold_bar/) | 72: 4-Segment Logarithmic Audio VU Meter with Peak-Hold LED Bar Graph | 1093 B |

## Batch 10 (73–80): Industrial Automation, PLC & Process Control

| # | Folder | Description | `firmware.hex` |
|---:|---|---|---:|
| 73 | [`73_4_20ma_current_loop_tx`](./73_4_20ma_current_loop_tx/) | 73 — Industrial 4–20 mA Current-Loop Transmitter | 2075 B |
| 74 | [`74_4_20ma_current_loop_rx`](./74_4_20ma_current_loop_rx/) | 74: Industrial 4–20 mA Current-Loop Receiver (NAMUR NE43) | 635 B |
| 75 | [`75_solenoid_peak_and_hold`](./75_solenoid_peak_and_hold/) | Example 75: 24V Industrial Solenoid Peak-and-Hold Driver | 1114 B |
| 76 | [`76_proportional_valve_dither`](./76_proportional_valve_dither/) | 76 — Proportional Hydraulic Valve Current Controller with Anti-Stiction Dither | 2218 B |
| 77 | [`77_conveyor_soft_start_jam`](./77_conveyor_soft_start_jam/) | 77: Industrial Conveyor Motor Soft-Starter with Locked-Rotor Jam Detection & Trip | 1163 B |
| 78 | [`78_tank_level_dual_pump_ctrl`](./78_tank_level_dual_pump_ctrl/) | 78: Industrial Fluid Tank Level Dual-Pump Lead/Lag Controller | 733 B |
| 79 | [`79_plc_24v_opto_io_module`](./79_plc_24v_opto_io_module/) | 79: 24V Industrial PLC Opto-Isolated Digital I/O Module | 582 B |
| 80 | [`80_stepper_cnc_endstop_homing`](./80_stepper_cnc_endstop_homing/) | 80: CNC Axis Stepper Homing Sequence with Limit-Switch Endstop & Back-Off Zeroing | 1085 B |

## Batch 11 (81–88): Automotive, Mobility & Embedded Powertrain

| # | Folder | Description | `firmware.hex` |
|---:|---|---|---:|
| 81 | [`81_fuel_injector_peak_hold`](./81_fuel_injector_peak_hold/) | 81 — Automotive Fuel Injector Peak-and-Hold Driver | 733 B |
| 82 | [`82_ignition_coil_dwell_ctrl`](./82_ignition_coil_dwell_ctrl/) | 82: Automotive Inductive Ignition Coil Dwell Controller | 1167 B |
| 83 | [`83_alternator_field_regulator`](./83_alternator_field_regulator/) | Example 83: Automotive 14.4V Alternator Rotor Field-Current Regulator | 1531 B |
| 84 | [`84_abs_wheel_speed_vr_sensor`](./84_abs_wheel_speed_vr_sensor/) | 84 — Automotive ABS VR Wheel-Speed Sensor & Lock-Up Valve Modulator | 1049 B |
| 85 | [`85_throttle_etc_hbridge_servo`](./85_throttle_etc_hbridge_servo/) | 85: Drive-by-Wire Electronic Throttle Control (ETC) H-Bridge Servo | 1891 B |
| 86 | [`86_power_window_anti_pinch`](./86_power_window_anti_pinch/) | 86: Automotive Power Window Anti-Pinch Auto-Reverse | 754 B |
| 87 | [`87_ebike_throttle_regen_ctrl`](./87_ebike_throttle_regen_ctrl/) | 87: E-Bike 36V Traction Controller with Hall Throttle & Regenerative Braking | 1249 B |
| 88 | [`88_lin_bus_transceiver_node`](./88_lin_bus_transceiver_node/) | 88: Automotive 12V Single-Wire LIN Bus Transceiver & Frame Tx/Rx Node | 1159 B |

## Batch 12 (89–96): Biomedical, Robotics, Wireless Power & Communications

| # | Folder | Description | `firmware.hex` |
|---:|---|---|---:|
| 89 | [`89_wireless_qi_tx_half_bridge`](./89_wireless_qi_tx_half_bridge/) | 89 — Qi Wireless Power Transfer (WPT) Resonant Half-Bridge TX | 1138 B |
| 90 | [`90_ecg_rpeak_detector_front`](./90_ecg_rpeak_detector_front/) | 90: Biomedical ECG AFE & Real-Time Pan-Tompkins R-Peak Detector | 819 B |
| 91 | [`91_pulse_oximeter_led_mux`](./91_pulse_oximeter_led_mux/) | Example 91: SpO2 Pulse Oximeter LED Multiplexer + TIA Receiver | 1940 B |
| 92 | [`92_tens_biphasic_stimulator`](./92_tens_biphasic_stimulator/) | 92 — Charge-Balanced Biphasic TENS Biomedical Nerve Stimulator | 639 B |
| 93 | [`93_line_follower_pid_robot`](./93_line_follower_pid_robot/) | 93: Differential-Drive Line-Follower Robot Closed-Loop Lateral PID Steering | 1650 B |
| 94 | [`94_ir_38khz_carrier_tx_rx`](./94_ir_38khz_carrier_tx_rx/) | 94: 38 kHz IR Carrier Modulator (NEC Burst) & Bandpass Receiver | 852 B |
| 95 | [`95_fsk_modem_bell202_tx`](./95_fsk_modem_bell202_tx/) | 95: Bell 202 AFSK / FSK Modem Transmitter with 6-Bit R-2R DAC | 901 B |
| 96 | [`96_piezo_energy_harvester_sshi`](./96_piezo_energy_harvester_sshi/) | 96: Piezoelectric Vibration Energy Harvester with Parallel-SSHI | 545 B |
