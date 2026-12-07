/*
 * Copyright (C) 2026 JXMP Audio
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

/* Both recordings are cut into frames of 5 ms. A frame is described by the shape of its spectrum (cepstrum: the vowel
 * or consonant, whatever the pitch, so harmonies work too), its level and how much starts in it. Then the lag of the
 * take against the guide is followed through the whole song (Viterbi): frames that fit are cheap, every change of the
 * lag costs something. Where nothing is sung the lag is free and simply goes on.
 */

#include <algorithm>
#include <cmath>
#include <cstring>

#include <fftw3.h>

#include "ardour/ardour.h"

#include "vocal_align.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

using std::vector;

namespace VocalAlign {

namespace {

const int n_cep  = 8;
const int n_mel  = 26;
const int n_feat = n_cep + 2;

struct Features {
	vector<float> f;     ///< n_feat per frame: cepstrum, level, onset
	vector<float> voice; ///< 0 (silent) .. 1 (sung) per frame
	int           n;
};

double
mel (double hz)
{
	return 1127.0 * std::log (1.0 + hz / 700.0);
}

double
hz (double m)
{
	return 700.0 * (std::exp (m / 1127.0) - 1.0);
}

Features
features (vector<float> const& x, double sr, int hop)
{
	int nfft = 512;
	while (nfft < sr * 0.032) {
		nfft *= 2;
	}
	const int win = (int) (sr * 0.025);

	Features r;
	r.n = (int) (x.size () / hop);
	r.f.assign ((size_t) r.n * n_feat, 0.f);
	r.voice.assign (r.n, 0.f);

	float*         in  = (float*) fftwf_malloc (sizeof (float) * nfft);
	fftwf_complex* out = (fftwf_complex*) fftwf_malloc (sizeof (fftwf_complex) * (nfft / 2 + 1));
	fftwf_plan     plan;
	{
		PBD::Mutex::Lock lk (ARDOUR::fft_planner_lock);
		plan = fftwf_plan_dft_r2c_1d (nfft, in, out, FFTW_ESTIMATE);
	}

	vector<float> w (win);
	for (int i = 0; i < win; ++i) {
		w[i] = 0.5f - 0.5f * std::cos (2 * M_PI * (i + 0.5) / win);
	}
	vector<double> edge (n_mel + 2);
	const double   m0 = mel (100), m1 = mel (std::min (8000.0, sr * 0.45));
	for (int b = 0; b < n_mel + 2; ++b) {
		edge[b] = hz (m0 + (m1 - m0) * b / (n_mel + 1)) * nfft / sr;
	}

	vector<float> lm ((size_t) r.n * n_mel);
	vector<float> level (r.n);
	for (int i = 0; i < r.n; ++i) {
		const int64_t s = (int64_t) i * hop + hop / 2 - win / 2;
		std::memset (in, 0, sizeof (float) * nfft);
		double e = 0;
		for (int k = 0; k < win; ++k) {
			const int64_t p = s + k;
			if (p >= 0 && p < (int64_t) x.size ()) {
				in[k] = x[p] * w[k];
				e += in[k] * in[k];
			}
		}
		level[i] = 10 * std::log10 (e / win + 1e-12);
		fftwf_execute (plan);
		for (int b = 0; b < n_mel; ++b) {
			double    sum = 0;
			const int lo  = std::max (1, (int) std::ceil (edge[b]));
			const int hi  = std::min (nfft / 2, (int) std::floor (edge[b + 2]));
			for (int k = lo; k <= hi; ++k) {
				const double g = k < edge[b + 1] ? (k - edge[b]) / (edge[b + 1] - edge[b]) : (edge[b + 2] - k) / (edge[b + 2] - edge[b + 1]);
				sum += g * (out[k][0] * out[k][0] + out[k][1] * out[k][1]);
			}
			lm[(size_t) i * n_mel + b] = 10 * std::log10 (sum + 1e-9);
		}
	}
	{
		PBD::Mutex::Lock lk (ARDOUR::fft_planner_lock);
		fftwf_destroy_plan (plan);
	}
	fftwf_free (in);
	fftwf_free (out);
	if (r.n == 0) {
		return r;
	}

	/* loud: the level of the louder sung parts; quiet: the room */
	vector<float> sorted (level);
	std::sort (sorted.begin (), sorted.end ());
	const float loud  = sorted[(size_t) (0.95 * (r.n - 1))];
	const float quiet = std::max (loud - 50.f, std::min (loud - 25.f, sorted[(size_t) (0.05 * (r.n - 1))] + 6.f));
	if (loud < -75) {
		return r; /* nothing in it */
	}

	/* bands far below the loudest are noise: cut there, or it would be compared */
	float top = -200;
	for (float v : lm) {
		top = std::max (top, v);
	}
	for (float& v : lm) {
		v = std::max (v, top - 65);
	}

	double        mean[n_cep] = { 0 }, var = 0, weight = 0;
	vector<float> flux (r.n, 0.f);
	for (int i = 0; i < r.n; ++i) {
		float* f     = &r.f[(size_t) i * n_feat];
		float* m     = &lm[(size_t) i * n_mel];
		r.voice[i]   = std::max (0.f, std::min (1.f, (level[i] - quiet) / 12.f));
		for (int c = 0; c < n_cep; ++c) {
			double s = 0;
			for (int b = 0; b < n_mel; ++b) {
				s += m[b] * std::cos (M_PI * (c + 1) * (b + 0.5) / n_mel);
			}
			f[c] = s * std::sqrt (2.0 / n_mel);
			mean[c] += r.voice[i] * f[c];
		}
		weight += r.voice[i];
		f[n_cep] = std::max (-1.f, std::min (0.2f, (level[i] - loud) / (loud - quiet)));
		if (i >= 2) {
			float const* q = m - 2 * n_mel;
			for (int b = 0; b < n_mel; ++b) {
				flux[i] += std::max (0.f, m[b] - q[b]);
			}
		}
	}
	/* another voice or microphone: compare the differences from its mean sound */
	weight = std::max (weight, 1e-9);
	for (int i = 0; i < r.n; ++i) {
		float* f = &r.f[(size_t) i * n_feat];
		for (int c = 0; c < n_cep; ++c) {
			f[c] -= mean[c] / weight;
			var += r.voice[i] * f[c] * f[c];
		}
	}
	const float scale = 1.0 / std::sqrt (var / weight + 1e-9);
	vector<float> fs (flux);
	std::sort (fs.begin (), fs.end ());
	const float fmax = std::max (1.f, fs[(size_t) (0.98 * (r.n - 1))]);
	for (int i = 0; i < r.n; ++i) {
		float* f = &r.f[(size_t) i * n_feat];
		for (int c = 0; c < n_cep; ++c) {
			f[c] *= scale;
		}
		f[n_cep + 1] = std::min (1.2f, flux[i] / fmax);
	}
	return r;
}

float
distance (Features const& a, int i, Features const& b, int j)
{
	if (j < 0 || j >= b.n) {
		return a.voice[i] * 1.5f;
	}
	const float v = std::max (a.voice[i], b.voice[j]);
	if (v <= 0) {
		return 0;
	}
	float const* p = &a.f[(size_t) i * n_feat];
	float const* q = &b.f[(size_t) j * n_feat];
	float        d = 0;
	for (int c = 0; c < n_cep; ++c) {
		d += (p[c] - q[c]) * (p[c] - q[c]);
	}
	/* two unrelated sung frames are about 1.4 apart */
	const float both = std::min (a.voice[i], b.voice[j]);
	return v * (both * std::min (1.6f, std::sqrt (d)) + 1.5f * std::fabs (p[n_cep] - q[n_cep]) + 1.2f * std::fabs (p[n_cep + 1] - q[n_cep + 1]));
}

/** The lag (frame of b - frame of a) at every frame of a. It changes by at most one frame per frame: nothing is played
 *  more than twice as fast. False when cancelled. */
bool
follow (Features const& a, Features const& b, int n, int L, vector<float>& lag, std::atomic<bool> const* cancel)
{
	const int      W    = 2 * L + 1;
	const float    step = 0.35f; ///< a change of the lag
	const float    away = 0.1f;  ///< a word close by rather than the same sound further away
	vector<float>  cost (W), next (W);
	vector<int8_t> from ((size_t) n * W);
	for (int i = 0; i < n; ++i) {
		if (cancel && *cancel) {
			return false;
		}
		for (int l = 0; l < W; ++l) {
			float  best = cost[l];
			int8_t d    = 0;
			if (l > 0 && cost[l - 1] + step < best) {
				best = cost[l - 1] + step;
				d    = -1;
			}
			if (l + 1 < W && cost[l + 1] + step < best) {
				best = cost[l + 1] + step;
				d    = 1;
			}
			next[l]                  = best + distance (a, i, b, i + l - L) + away * std::abs (l - L) / L;
			from[(size_t) i * W + l] = d;
		}
		/* (the sum of a long song would lose its small digits) */
		const float low = *std::min_element (next.begin (), next.end ());
		for (int l = 0; l < W; ++l) {
			cost[l] = next[l] - low;
		}
	}
	lag.resize (n);
	int l = std::min_element (cost.begin (), cost.end ()) - cost.begin ();
	for (int i = n - 1; i >= 0; --i) {
		lag[i] = l - L;
		l += from[(size_t) i * W + l];
	}
	return true;
}

} // namespace

Result
align (vector<float> const& guide, vector<float> const& take, double sr, double max_shift, std::atomic<bool> const* cancel)
{
	Result         res;
	const int      hop = std::max (1, (int) std::lround (sr / 200));
	Features const g   = features (guide, sr, hop);
	Features const t   = features (take, sr, hop);
	const int      n   = std::min (g.n, t.n);
	const int      L   = std::max (1, (int) std::lround (max_shift * sr / hop));

	if (n < 20) {
		return res;
	}

	vector<float> lag, back;
	if (!follow (g, t, n, L, lag, cancel) || !follow (t, g, n, L, back, cancel)) {
		return res;
	}

	/* The way back from the take has to end where it began. Where it does not, the sound alone does not tell which
	 * place is meant: these go along with the ones before and after. */
	int last = -1;
	for (int i = 0; i < n; ++i) {
		const int j = i + (int) lag[i];
		if (j < 0 || j >= n || std::fabs (lag[i] + back[j]) > 4 || (g.voice[i] <= 0 && t.voice[j] <= 0)) {
			continue;
		}
		for (int k = last + 1; k < i; ++k) {
			lag[k] = last < 0 ? lag[i] : lag[last] + (lag[i] - lag[last]) * (k - last) / (i - last);
		}
		last = i;
	}
	if (last < 0) {
		return res;
	}
	for (int k = last + 1; k < n; ++k) {
		lag[k] = lag[last];
	}

	/* how well does it fit? compared with the same two recordings at wrong places */
	double fit = 0, off = 0, sung = 0, moved = 0;
	for (int i = 0; i < n; ++i) {
		const int j = i + (int) std::lround (lag[i]);
		if (j < 0 || j >= n || g.voice[i] < 0.5f || t.voice[j] < 0.5f) {
			continue;
		}
		fit += distance (g, i, t, j);
		off += distance (g, i, t, (j + n / 3) % n) * 0.5 + distance (g, i, t, (j + n / 2) % n) * 0.5;
		moved += std::fabs (lag[i]);
		sung += 1;
	}
	if (sung < 20) {
		return res;
	}
	res.match  = std::max (0.0, std::min (1.0, 1.0 - fit / std::max (off, 1e-9)));
	res.before = moved / sung * hop / sr * 1000;

	/* steps of whole frames -> a smooth curve (30 ms to both sides) */
	vector<float> smooth (n);
	const int     R = 6;
	for (int i = 0; i < n; ++i) {
		double s = 0, w = 0;
		for (int k = std::max (0, i - R); k <= std::min (n - 1, i + R); ++k) {
			const double a = 1.0 - std::abs (k - i) / (R + 1.0);
			s += a * lag[k];
			w += a;
		}
		smooth[i] = s / w;
	}

	/* as few points as describe the curve to 2 ms */
	vector<char>                      keep (n, 0);
	vector<std::pair<int, int> >      todo (1, std::make_pair (0, n - 1));
	const float                       tol = 0.4f;
	keep[0] = keep[n - 1] = 1;
	while (!todo.empty ()) {
		const std::pair<int, int> s = todo.back ();
		todo.pop_back ();
		int   at = -1;
		float mx = tol;
		for (int i = s.first + 1; i < s.second; ++i) {
			const float y = smooth[s.first] + (smooth[s.second] - smooth[s.first]) * (i - s.first) / (float) (s.second - s.first);
			if (std::fabs (smooth[i] - y) > mx) {
				mx = std::fabs (smooth[i] - y);
				at = i;
			}
		}
		if (at >= 0) {
			keep[at] = 1;
			todo.push_back (std::make_pair (s.first, at));
			todo.push_back (std::make_pair (at, s.second));
		}
	}
	for (int i = 0; i < n; ++i) {
		if (!keep[i]) {
			continue;
		}
		const int64_t dst = (int64_t) i * hop + hop / 2;
		const int64_t src = dst + std::llround (smooth[i] * hop);
		if (res.points.empty () || (src - res.points.back ().first >= 2 * hop && dst - res.points.back ().second >= 2 * hop)) {
			res.points.push_back (Point (src, dst));
		}
	}
	return res;
}

/** Both ways of the map: `in` and `out` are the members of a point to go from and to */
static double
map_position (vector<Point> const& p, double x, int64_t Point::*in, int64_t Point::*out)
{
	if (p.empty ()) {
		return x;
	}
	if (x <= p.front ().*in) {
		return x + (p.front ().*out - p.front ().*in);
	}
	if (x >= p.back ().*in) {
		return x + (p.back ().*out - p.back ().*in);
	}
	vector<Point>::const_iterator b = std::upper_bound (p.begin (), p.end (), x, [in] (double v, Point const& q) { return v < q.*in; });
	vector<Point>::const_iterator a = b - 1;
	return *a.*out + (x - *a.*in) * (double) (*b.*out - *a.*out) / (double) (*b.*in - *a.*in);
}

double
to_out (vector<Point> const& p, double src)
{
	return map_position (p, src, &Point::first, &Point::second);
}

double
to_src (vector<Point> const& p, double out)
{
	return map_position (p, out, &Point::second, &Point::first);
}

void
warp (vector<vector<float> > const& in, double sr, vector<Point> const& points, vector<vector<float> >& out, std::atomic<bool> const* cancel)
{
	const int64_t len = in.empty () ? 0 : in[0].size ();
	const int64_t H   = (int64_t) (sr * 0.015);
	const int64_t N   = 2 * H;
	const int64_t T   = (int64_t) (sr * 0.008);

	out.assign (in.size (), vector<float> (len, 0.f));
	if (len == 0) {
		return;
	}

	/* the same windows for all channels, chosen by their sum; silence around it, so no check is needed below */
	const int64_t pad = N + T + 8;
	vector<float> mono (len + 2 * pad, 0.f);
	for (auto const& c : in) {
		for (int64_t i = 0; i < len; ++i) {
			mono[pad + i] += c[i];
		}
	}
	vector<float> w (N);
	for (int64_t i = 0; i < N; ++i) {
		w[i] = 0.5 - 0.5 * std::cos (2 * M_PI * (i + 0.5) / N);
	}

	int64_t prev  = 0;
	bool    first = true;
	for (int64_t o = -H; o < len; o += H) {
		if (cancel && *cancel) {
			return;
		}
		const int64_t want = std::llround (to_src (points, o + H)) - H;
		const int64_t cont = prev + H; /* where the last window goes on */
		int64_t       best = want;

		if (!first && std::llabs (cont - want) <= sr * 0.001) {
			best = cont;
		} else if (!first && cont >= -N && cont <= len && want >= -N && want <= len) {
			float const* a  = &mono[pad + cont];
			double       aa = 1e-9;
			for (int64_t i = 0; i < N; ++i) {
				aa += a[i] * a[i];
			}
			auto score = [&] (int64_t c, int step) {
				float const* b  = &mono[pad + c];
				double       ab = 0, bb = 1e-9;
				for (int64_t i = 0; i < N; i += step) {
					ab += a[i] * b[i];
					bb += b[i] * b[i];
				}
				const double d = (c - want) / (double) T;
				return ab * std::sqrt (step) / std::sqrt (aa * bb) - 0.3 * d * d;
			};
			const int64_t lo = std::max (-N, want - T), hi = std::min (len, want + T);
			double        s  = -1e30;
			for (int64_t c = lo; c <= hi; c += 4) {
				const double x = score (c, 4);
				if (x > s) {
					s    = x;
					best = c;
				}
			}
			const int64_t m = best;
			s               = -1e30;
			for (int64_t c = std::max (lo, m - 4); c <= std::min (hi, m + 4); ++c) {
				const double x = score (c, 1);
				if (x > s) {
					s    = x;
					best = c;
				}
			}
		}

		for (size_t c = 0; c < in.size (); ++c) {
			for (int64_t i = std::max ((int64_t) 0, -o); i < N && o + i < len; ++i) {
				const int64_t p = best + i;
				if (p >= 0 && p < len) {
					out[c][o + i] += w[i] * in[c][p];
				}
			}
		}
		prev  = best;
		first = false;
	}
}

} // namespace VocalAlign
