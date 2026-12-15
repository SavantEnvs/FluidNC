# Reading a low numbered parameter loads an invalid `axis_t`

Reproduce: `/mayhem/fluidnc_sim gcode flow.nc` (line 2, `G1 X[#1*2]`, is the trigger).

- **Cause:** `get_numbered_param()` (`FluidNC/src/Parameters.cpp:157-160`) calls
  `axis_from_id(id, key)` for every axis-parameter block, which does
  `static_cast<axis_t>(id - index)`. For `#1` (below every block base, e.g. 5221) the difference
  is a huge unsigned value outside the enum's range; UBSan reports
  `load of value 4294962136, which is not a valid value for type 'axis_t'`.
- **Impact:** undefined behavior on any G-code expression that reads a numbered parameter
  outside the axis blocks; `is_axis()` happens to reject it today.
- **Fix:** compare `id` against the block range (`id >= key && id < key + MAX_N_AXIS`) before
  converting to `axis_t`.
