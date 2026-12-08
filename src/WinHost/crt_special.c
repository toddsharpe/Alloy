// The special functions of the math library: the error function and its complement, the gamma function, and the Bessel functions of the first and second kinds
#include "host.h"
#include "crt.h"

double sin(double x);
double cos(double x);
double exp(double x);
double log(double x);
double pow(double x, double y);
double sqrt(double x);
double floor(double x);
double fabs(double x);
double fmod(double x, double y);

#define PhxPi 3.14159265358979323846
#define PhxRootPi 1.7724538509055160273
#define PhxRootTwoPi 2.5066282746310005024
#define PhxEuler 0.57721566490153286061
#define PhxLargeArgument 25.0
#define PhxRescale 1e100

static double PhxSpecialNan(void)
{
	union { double Value; unsigned __int64 Bits; } both;
	both.Bits = 0x7FF8000000000000ULL;
	return both.Value;
}

static double PhxSpecialInfinity(void)
{
	union { double Value; unsigned __int64 Bits; } both;
	both.Bits = 0x7FF0000000000000ULL;
	return both.Value;
}

// exp(-x*x) without the rounding of x*x reaching the exponent: z is x with its low half cleared, so z*z is exact and the rest is a small correction
static double PhxExpMinusSquare(double x)
{
	union { double Value; unsigned __int64 Bits; } both;
	both.Value = x;
	both.Bits &= 0xFFFFFFFF00000000ULL;
	double z = both.Value;
	return exp(-z * z) * exp((z - x) * (z + x));
}

// Below 1 the series whose terms are all positive, so nothing cancels
static double PhxErfSeries(double x)
{
	double term = x, total = x;
	for (int n = 0; n < 200; n++)
	{
		term *= 2.0 * x * x / (2 * n + 3);
		total += term;
		if (term < total * 1e-17)
			break;
	}
	return 2.0 / PhxRootPi * PhxExpMinusSquare(x) * total;
}

// From 1 up the continued fraction of the complement, taken from far enough down that what is left out does not show
static double PhxErfcFraction(double x)
{
	double tail = x;
	for (int k = (int)(200.0 / (x * x)) + 12; k > 0; k--)
		tail = x + (k * 0.5) / tail;
	return PhxExpMinusSquare(x) / (PhxRootPi * tail);
}

PHXAPI double erf(double x)
{
	double size = fabs(x);
	if (x != x)
		return x;
	double result = size < 1.0 ? PhxErfSeries(size) : size < 6.0 ? 1.0 - PhxErfcFraction(size) : 1.0;
	return x < 0 ? -result : result;
}

PHXAPI double erfc(double x)
{
	double size = fabs(x);
	if (x != x)
		return x;
	double result = size < 1.0 ? 1.0 - PhxErfSeries(size) : size < 27.3 ? PhxErfcFraction(size) : 0.0;
	return x < 0 ? 2.0 - result : result;
}

PHXAPI float erff(float x)
{
	return (float)erf(x);
}

PHXAPI float erfcf(float x)
{
	return (float)erfc(x);
}

// Lanczos' approximation where it is at its best, between a half and two; larger arguments are walked up to from there a factor at a time, which keeps the error to a few units where a power would multiply it, and smaller ones are reflected
PHXAPI double tgamma(double x)
{
	static const double lanczos[9] = { 0.99999999999980993, 676.5203681218851, -1259.1392167224028, 771.32342877765313, -176.61502916214059, 12.507343278686905, -0.13857109526572012, 9.9843695780195716e-6, 1.5056327351493116e-7 };
	if (x != x)
		return x;
	if (x == floor(x))
	{
		if (x == 0)
		{
			errno = ERANGE;
			return 1.0 / x;
		}
		if (x < 0)
		{
			errno = EDOM;
			return PhxSpecialNan();
		}
		if (x <= 171)
		{
			double product = 1.0;
			for (int i = 2; i < (int)x; i++)
				product *= i;
			return product;
		}
	}
	if (x < 0.5)
	{
		double whole = floor(x);
		double part = x - whole;
		double sine = sin(PhxPi * (part > 0.5 ? 1.0 - part : part));
		return PhxPi / ((fmod(whole, 2.0) != 0 ? -sine : sine) * tgamma(1.0 - x));
	}
	if (x > 171.7)
	{
		errno = ERANGE;
		return PhxSpecialInfinity();
	}
	if (x >= 2.0)
	{
		double base = x - floor(x) + 1.0;
		double product = tgamma(base);
		for (; base < x - 0.5; base += 1.0)
			product *= base;
		return product;
	}
	x -= 1.0;
	double sum = lanczos[0];
	for (int i = 1; i < 9; i++)
		sum += lanczos[i] / (x + i);
	double shifted = x + 7.5;
	return PhxRootTwoPi * pow(shifted, x + 0.5) * exp(-shifted) * sum;
}

PHXAPI float tgammaf(float x)
{
	return (float)tgamma(x);
}

// Far from the origin, Hankel's expansion of the order 0 or 1 pair; its terms shrink until about twice the argument and what follows is left out
static void PhxBesselLarge(int order, double x, double* first, double* second)
{
	double mu = 4.0 * order * order;
	double p = 1.0, q = 0.0, term = 1.0;
	for (int k = 1; k < 60; k++)
	{
		double odd = 2.0 * k - 1.0;
		double next = term * (mu - odd * odd) / (k * 8.0 * x);
		if (fabs(next) > fabs(term) && k > 2)
			break;
		term = next;
		double signedTerm = (k / 2) % 2 == 0 ? term : -term;
		if (k % 2 == 1)
			q += signedTerm;
		else
			p += signedTerm;
		if (fabs(term) < 1e-17)
			break;
	}
	// The sum and the difference of the sine and cosine give the shifted angle's own; whichever of the two cancels is had from the other and the double angle
	double sine = sin(x), cosine = cos(x);
	double difference = sine - cosine, sum = sine + cosine;
	double twice = -cos(2.0 * x);
	if (sine * cosine < 0)
		sum = twice / difference;
	else
		difference = twice / sum;
	double scale = sqrt(1.0 / (PhxPi * x));
	double shiftedCosine = order == 0 ? sum : difference;
	double shiftedSine = order == 0 ? difference : -sum;
	*first = scale * (p * shiftedCosine - q * shiftedSine);
	*second = scale * (p * shiftedSine + q * shiftedCosine);
}

// Nearer the origin, Miller's recurrence: started above where the functions matter and run downwards it gives every order of the first kind up to a factor, which their sum fixes, and Neumann's series make the second kind's orders 0 and 1 from the same terms
static void PhxBesselSmall(double x, double* j0, double* j1, double* y0, double* y1)
{
	double upper = 0.0, here = 1.0, norm = 0.0, sum0 = 0.0, sum1 = 0.0, one = 0.0;
	for (int k = 2 * ((int)x + 20); k > 0; k--)
	{
		if (k % 2 == 0)
		{
			int half = k / 2;
			norm += 2.0 * here;
			sum0 += (half % 2 == 0 ? here : -here) / half;
		}
		else if (k >= 3)
		{
			int half = (k - 1) / 2;
			sum1 += (half % 2 == 0 ? here : -here) * k / (half * (half + 1.0));
		}
		if (k == 1)
			one = here;
		double lower = 2.0 * k / x * here - upper;
		upper = here;
		here = lower;
		if (fabs(here) > PhxRescale)
		{
			upper /= PhxRescale;
			here /= PhxRescale;
			norm /= PhxRescale;
			sum0 /= PhxRescale;
			sum1 /= PhxRescale;
			one /= PhxRescale;
		}
	}
	norm += here;
	double logarithm = log(x / 2.0);
	*j0 = here / norm;
	*j1 = one / norm;
	*y0 = 2.0 / PhxPi * (logarithm + PhxEuler) * *j0 - 4.0 / PhxPi * (sum0 / norm);
	*y1 = -2.0 / (PhxPi * x) * *j0 + 2.0 / PhxPi * (logarithm - 1.0 + PhxEuler) * *j1 - 2.0 / PhxPi * (sum1 / norm);
}

// Orders 0 and 1 of both kinds for a positive argument
static void PhxBessel(double x, double* j0, double* j1, double* y0, double* y1)
{
	if (x <= PhxLargeArgument)
	{
		PhxBesselSmall(x, j0, j1, y0, y1);
		return;
	}
	PhxBesselLarge(0, x, j0, y0);
	PhxBesselLarge(1, x, j1, y1);
}

// The first kind at any order: upwards from orders 0 and 1 while the order is below the argument, where that is stable, and above it downwards from well beyond the order, scaled by whichever of the two is the larger
PHXAPI double _jn(int order, double x)
{
	double sign = 1.0, j0, j1, y0, y1;
	if (x != x)
		return x;
	if (order < 0)
	{
		order = -order;
		sign = order % 2 != 0 ? -sign : sign;
	}
	if (x < 0)
	{
		x = -x;
		sign = order % 2 != 0 ? -sign : sign;
	}
	if (x == 0 || x == PhxSpecialInfinity())
		return order == 0 && x == 0 ? 1.0 : 0.0;
	PhxBessel(x, &j0, &j1, &y0, &y1);
	if (order == 0)
		return j0;
	if (order == 1)
		return sign * j1;
	if (order < x)
	{
		double below = j0, at = j1;
		for (int k = 1; k < order; k++)
		{
			double above = 2.0 * k / x * at - below;
			below = at;
			at = above;
		}
		return sign * at;
	}
	double upper = 0.0, here = 1.0, found = 0.0;
	double start = (double)order + sqrt(160.0 * order) + (x < 1e6 ? x : 1e6);
	for (int k = 2 * ((int)start / 2) + 2; k > 0; k--)
	{
		if (k == order)
			found = here;
		double lower = 2.0 * k / x * here - upper;
		upper = here;
		here = lower;
		if (fabs(here) > PhxRescale)
		{
			upper /= PhxRescale;
			here /= PhxRescale;
			found /= PhxRescale;
		}
	}
	return sign * (fabs(j0) >= fabs(j1) ? found * j0 / here : found * j1 / upper);
}

PHXAPI double _j0(double x)
{
	return _jn(0, x);
}

PHXAPI double _j1(double x)
{
	return _jn(1, x);
}

// The second kind exists to the right of the origin only, and its recurrence is stable upwards at every order
PHXAPI double _yn(int order, double x)
{
	double sign = 1.0, j0, j1, y0, y1;
	if (x != x)
		return x;
	if (x < 0)
	{
		errno = EDOM;
		return PhxSpecialNan();
	}
	if (x == 0)
	{
		errno = ERANGE;
		return -PhxSpecialInfinity();
	}
	if (x == PhxSpecialInfinity())
		return 0.0;
	if (order < 0)
	{
		order = -order;
		sign = order % 2 != 0 ? -sign : sign;
	}
	PhxBessel(x, &j0, &j1, &y0, &y1);
	if (order == 0)
		return y0;
	double below = y0, at = y1;
	for (int k = 1; k < order && at != -PhxSpecialInfinity(); k++)
	{
		double above = 2.0 * k / x * at - below;
		below = at;
		at = above;
	}
	return sign * at;
}

PHXAPI double _y0(double x)
{
	return _yn(0, x);
}

PHXAPI double _y1(double x)
{
	return _yn(1, x);
}
