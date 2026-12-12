#pragma once

namespace phasar::timing {

/// TDB - TT for an observer on the rotating Earth, in seconds.
///
/// Implements the Fairhead & Bretagnon (1990) planetary series (the model
/// adopted by IAU 2006 and used by ERFA's eraDtdb) plus the small
/// topocentric terms of Moyer (1981) / Murray (1983). Accuracy is better
/// than a few nanoseconds for 1950-2050.
///
/// \param jd_tt                TT Julian date
/// \param ut1_fraction        UT1 fraction of a day (UTC is adequate, the
///                            difference is far below this model's floor)
/// \param east_longitude_rad  observer's east longitude, radians
/// \param u_km                distance from the Earth's rotation axis, km
/// \param v_km                distance from the equatorial plane, km
double tdb_minus_tt_seconds(double jd_tt, double ut1_fraction, double east_longitude_rad,
                            double u_km, double v_km);

} // namespace phasar::timing
