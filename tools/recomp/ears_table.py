#!/usr/bin/env python3
"""ears_table.py <a data set of OpenAL Soft's, .mhr> > runtime/quest_ears_table.h
A set of measured ears (docs/hrtf.txt there: MinPHR03, one ear, 48 kHz), as numbers for quest_ears.c."""
import struct, sys
import numpy

data = open(sys.argv[1], 'rb').read()
assert data[:8] == b'MinPHR03'
rate, kind, taps, fields = struct.unpack_from('<IBBB', data, 8)
assert rate == 48000 and kind == 0 and fields == 1
distance, heights = struct.unpack_from('<HB', data, 15)
around = list(data[18:18 + heights])
at, total = 18 + heights, sum(around)
assert heights % 2 and len(data) == at + total * taps * 3 + total
LONG, KEEP, AROUND = 8192, 72, 36
# From underfoot to overhead every ten degrees, and all around as well.
HEIGHTS = [(h, AROUND) for h in range(-90, 91, 10)]

def ring(high, wanted):
    """Of a height and as many directions around as are wanted: what the left ear has, as loud as each frequency is, and how late (in samples)."""
    def one(row):
        first, n = sum(around[:row]), around[row]
        raw = numpy.array([[int.from_bytes(data[at + (a * taps + t) * 3:][:3], 'little', signed=True) for t in range(taps)] for a in range(first, first + n)]) / 2 ** 23
        return numpy.log(numpy.maximum(numpy.abs(numpy.fft.rfft(raw, LONG)), 1e-5)), numpy.array([data[at + total * taps * 3 + a] / 4 for a in range(first, first + n)])
    place = (high + 90) / 180 * (heights - 1)
    low, part = int(min(place, heights - 2)), place - int(min(place, heights - 2))
    rows = [(one(low + k), w) for k, w in ((0, 1 - part), (1, part)) if w > 1e-6]
    n = wanted or len(rows[0][0][0])
    loud, late = 0, 0
    for (l, d), w in rows:
        x = numpy.arange(n) * len(d) / n
        a, b, f = numpy.floor(x).astype(int) % len(d), (numpy.floor(x).astype(int) + 1) % len(d), x - numpy.floor(x)
        loud, late = loud + w * (l[a] * (1 - f)[:, None] + l[b] * f[:, None]), late + w * (d[a] * (1 - f) + d[b] * f)
    return loud, late

# The measurement has little under 200 Hz (its loudspeaker had not), where a head hides nothing: both ears hear it as loud from anywhere. So under
# that it is level with what all directions have on average from 300 to 700 Hz, and up to 500 Hz it goes over into what was measured.
hertz = numpy.fft.rfftfreq(LONG, 1 / rate)
over = numpy.clip(numpy.log2(numpy.maximum(hertz, 1) / 150) / numpy.log2(500 / 150), 0, 1)
over = over * over * (3 - 2 * over)
even = ring(0, 0)[0][:, (hertz > 300) & (hertz < 700)].mean()
def early(loud):
    """As early as can be with that loudness (minimum phase), as it was."""
    folded = numpy.fft.irfft(even * (1 - over) + loud * over, LONG)
    folded[:, 1:LONG // 2] *= 2
    folded[:, LONG // 2 + 1:] = 0
    made = numpy.fft.irfft(numpy.exp(numpy.fft.rfft(folded, LONG)), LONG)[:, :KEEP]
    made[:, -16:] *= numpy.cos(numpy.linspace(0, numpy.pi / 2, 16)) ** 2
    return made
def smooth(delay):
    """The delays were taken from where each response sets in, which jumps by up to a quarter of a millisecond where little is heard: heard as a jerk as
    the head turns. So they are laid on a smooth curve all around, which what is far off it does not pull at."""
    angle = numpy.arange(len(delay)) * 2 * numpy.pi / len(delay)
    waves = numpy.stack([numpy.ones(len(delay))] + [f(k * angle) for k in range(1, 5) for f in (numpy.sin, numpy.cos)], 1)
    weight = numpy.ones(len(delay))
    for _ in range(200):
        fit = numpy.linalg.lstsq(waves * weight[:, None], delay * weight, rcond=None)[0]
        weight = 1 / numpy.sqrt(numpy.maximum(numpy.abs(waves @ fit - delay), 0.05))
    return waves @ fit

rings = [ring(*h) for h in HEIGHTS]
# A sound between two heights comes from both at once: so they are to be equally late, both ears taken together. What tells a place is one ear's against the other's.
late = [smooth(d) for _, d in rings]
late = [d - d.mean() for d in late]
soonest = min(d.min() for d in late)
made = numpy.array([early(loud) for loud, _ in rings])
scale = numpy.abs(made).max() / 32767
print('// Made by tools/recomp/ears_table.py from OpenAL Soft\'s "Default HRTF.mhr" of 2022: the ears of KEMAR, a dummy head, as Bill Gardner and')
print('// Keith Martin measured them at the MIT Media Lab in 1994 (free to use, naming them), %d.%d m away (what is below 40 degrees down was not, and is' % (distance // 1000, distance % 1000 // 100))
print('// made up there).')
print('// One ear: the left one\'s, from underfoot to overhead every ten degrees, and at each height by how far to the right of the front a sound is, all around.')
print('// Its bass, which it has too little of, is made up for there.')
print('enum { EAR_HEIGHTS = %d, EAR_AROUND = %d, EAR_TAPS = %d };' % (len(HEIGHTS), AROUND, KEEP))
print('static const float ear_scale = %.7gf;' % scale)
print('static const short ear_response[EAR_HEIGHTS][EAR_AROUND][EAR_TAPS] = {')
for height in made:
    print('  {')
    for one in height: print('    {' + ','.join('%d' % round(h / scale) for h in one) + '},')
    print('  },')
print('};')
print('static const float ear_delay[EAR_HEIGHTS][EAR_AROUND] = { // samples')
for d in late: print('    {' + ','.join('%.2ff' % (v - soonest) for v in d) + '},')
print('};')
