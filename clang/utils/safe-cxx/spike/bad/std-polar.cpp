// polar is undefined for a negative or NaN radius (issue #140).
// expect: 'polar' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <complex>
std::complex<double> f(double r, double t) { return std::polar(r, t); }
