# ModbusVFD without `max_RPM` overflows the speed-map scaler

Reproduce: `/mayhem/fluidnc_sim config modbus_vfd.yaml`.

- **Cause:** `ModbusVFD::_maxRPM` defaults to `0xffffffff` (`ModbusVFD.h:47`). When the config
  sets no `max_RPM` (and no `get_max_rpm_cmd`), `ModbusVFD.cpp:275` calls
  `vfd->setupSpeeds(0xffffffff)`, and `Spindle::setupSpeeds` (`Spindles/Spindle.cpp:97`) converts
  `scale * 65536` (about 1.2e10) to `uint32_t`. UBSan: `1.17281e+10 is outside the range of
  representable values of type 'unsigned int'` (with no `speed_map`, the same at line 102).
- **Impact:** float-to-int overflow (UB) on boot from a plausible config; the speed map then holds
  garbage scalers. Near upstream fix 4a18985947 (ModbusVFD rpm scaling overflow).
- **Fix:** require `max_RPM` (or a successful `get_max_rpm_cmd`) before `setupSpeeds`, and clamp
  the scaler.
- Note: adding `min_RPM: 0` / `max_RPM: 24000` to this config instead makes the run hang (the
  simulated UART never answers the polling loop), so it is not shipped as a seed either.
