# S10 s91: the u7 count cut (the form of W/s10/u5-counts.py; plus the 2 u7 quotientd row keys: witness, demo).
import sys
W = '/Users/oobi/Documents/quotient-lang-work'
logp = sys.argv[1] if len(sys.argv) > 1 else W + '/s10b/gate-u2.log'
outp = sys.argv[2] if len(sys.argv) > 2 else W + '/s10b/u2-gate-counts.txt'
log = open(logp).read().splitlines()
exp = open(W + '/s10/base-gate-expected.txt').read().splitlines()
ref = open(W + '/s10b/u2-ref-counts.txt').read().splitlines()
keys = [e.split(':')[0] + ':' if ':' in e else e.split(' ')[0] + ' ' for e in exp]
nkeys = ['nodetool modules:', 'nodetool malformed modules:', 'nodetool page-edge rows:', 'sha256 vectors:', 'bls12381 field:', 'quotientd trace rows:', 'quotientd bound rows:', 'quotientd reject rows:', 'quotientd def rows:', 'quotientd two rows:', 'quotientd merge rows:', 'quotientd bad pool rows:', 'quotientd bound query rows:', 'quotientd trace query rows:', 'quotientd bad key rows:', 'quotientd merge pool 4 rows:', 'quotientd witness rows:', 'quotientd demo rows:']
hits = [(k, [l for l in log if l.startswith(k)]) for k in keys + nkeys]
multi = [(k, len(h)) for k, h in hits if len(h) != 1]
out = [l for k, h in hits for l in h]
open(outp, 'w').write('\n'.join(out) + '\n')
peak = [l for l in log if l.startswith('PEAK_KB ')]
print('log', logp)
print('keys not 1 hit:', multi)
print('lines', len(out), 'ref', len(ref), 'same' if out == ref else 'DIFFERS', peak)
print('\n'.join(['ref: ' + r for r in ref if r not in out] + ['got: ' + o for o in out if o not in ref]))
other = [l for l in log if ('checked' in l or 'lowered' in l or 'refused' in l or 'valid' in l) and l not in out]
print('other count lines:', other)
sys.exit(0 if (out == ref and not multi) else 1)
