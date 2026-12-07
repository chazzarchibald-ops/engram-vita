# Writes ca_certs.h: the certificate authorities the installer trusts when it
# asks GitHub for a new version, or Google Fonts for a font. The installer does
# its own TLS (curl on mbedTLS, net.c), as GitHub no longer takes the ciphers
# the Vita's own library offers, so this list is all it trusts: every host it
# talks to must chain to one of these.
#   python make_ca_certs.py     (Windows, with openssl on the path, online)
# The roots come from Windows's own list of trusted roots, picked by their
# SHA-256 fingerprints, and from their owners' sites over HTTPS where Windows
# hasn't fetched them. The intermediates are kept only if they chain to one of
# those roots. At the end every host is tried with the list, over TLS 1.3 and
# over TLS 1.2 with RSA and with ECDSA certificates, and a host that doesn't
# verify stops it.
import hashlib
import os
import ssl
import subprocess
import tempfile
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
ROOTS = {
    'e793c9b02fd8aa13e21c31228accb08119643b749c898964b1746d46c3d4cbd2': 'USERTrust RSA Certification Authority (github.com, api.github.com)',
    '4ff460d54b9c86dabfbcfc5712e0400d2bed3fbc4d4fbdaa86e06adcd2a9ad7a': 'USERTrust ECC Certification Authority (the same, with ECDSA)',
    '7bb647a62aeeac88bf257aa522d01ffea395e0ab45c73f93f65654ec38f25a06': 'Sectigo Public Server Authentication Root R46 (the same two)',
    '96bcec06264976f37460779acf28c5a7cfe8a3c0aae11a8ffcee05c0bddf08c6': "ISRG Root X1 (Let's Encrypt: raw.githubusercontent.com and the release files)",
    'ebd41040e4bb3ec742c9e381d31ef2a41a48b6685c96e7cef3c1df6cd4331c99': 'GlobalSign Root CA (Google Fonts, through GTS Root R1)',
}
FETCHED_ROOTS = [
    ('https://i.pki.goog/r1.crt', 'GTS Root R1 (Google Fonts)'),
    ('https://i.pki.goog/r2.crt', 'GTS Root R2 (Google Fonts)'),
    ('https://i.pki.goog/r3.crt', 'GTS Root R3 (Google Fonts, ECDSA)'),
    ('https://i.pki.goog/r4.crt', 'GTS Root R4 (Google Fonts, ECDSA)'),
    ('https://letsencrypt.org/certs/isrg-root-x2.der', "ISRG Root X2 (Let's Encrypt, ECDSA)"),
]
INTERMEDIATE = 'Sectigo Public Server Authentication CA DV R36'
HOSTS = ['api.github.com', 'github.com', 'codeload.github.com', 'raw.githubusercontent.com',
         'objects.githubusercontent.com', 'release-assets.githubusercontent.com', 'fonts.google.com',
         'fonts.googleapis.com', 'fonts.gstatic.com']


def pem_of(der):
    return ssl.DER_cert_to_PEM_cert(der)


def der_of(data):
    return ssl.PEM_cert_to_DER_cert(data.decode()) if data.lstrip().startswith(b'-----') else data


def subject(der):
    out = subprocess.run(['openssl', 'x509', '-noout', '-subject', '-enddate'], input=pem_of(der).encode(),
                         capture_output=True, check=True).stdout.decode()
    return ', '.join(line.strip() for line in out.splitlines() if line.strip())


def verify(roots, leaf_der, middles=()):
    with tempfile.TemporaryDirectory() as tmp:
        roots_file, middle_file, leaf = (os.path.join(tmp, n) for n in ('roots.pem', 'middle.pem', 'leaf.pem'))
        open(roots_file, 'w').write(''.join(pem_of(d) for d in roots))
        open(leaf, 'w').write(pem_of(leaf_der))
        args = ['openssl', 'verify', '-no-CApath', '-CAfile', roots_file]
        if middles:
            open(middle_file, 'w').write(''.join(pem_of(d) for d in middles))
            args += ['-untrusted', middle_file]
        check = subprocess.run(args + [leaf], capture_output=True)
        return check.returncode == 0, check.stderr.decode()


certs = []  # (note, der)
found = {}
for der, encoding, _ in ssl.enum_certificates('ROOT'):
    if encoding == 'x509_asn':
        found[hashlib.sha256(der).hexdigest()] = der
for fingerprint, note in ROOTS.items():
    if fingerprint not in found:
        raise SystemExit('Windows has no root ' + note)
    certs.append((note, found[fingerprint]))
for url, note in FETCHED_ROOTS:
    der = der_of(urllib.request.urlopen(url, timeout=20).read())
    ok, why = verify([der], der)
    if not ok:
        raise SystemExit(note + ' is not a self-signed root: ' + why)
    certs.append((note, der))

# the intermediate, as api.github.com sends it to a client that only speaks RSA
shown = subprocess.run(['openssl', 's_client', '-connect', 'api.github.com:443', '-servername', 'api.github.com',
                        '-tls1_2', '-cipher', 'ECDHE-RSA-AES128-GCM-SHA256:AES128-GCM-SHA256', '-showcerts'],
                       input=b'', capture_output=True).stdout.decode()
chain = [ssl.PEM_cert_to_DER_cert('-----BEGIN CERTIFICATE-----' + part.split('-----END CERTIFICATE-----')[0] +
                                  '-----END CERTIFICATE-----\n')
         for part in shown.split('-----BEGIN CERTIFICATE-----')[1:]]
middle = [der for der in chain if ('CN=' + INTERMEDIATE) in subject(der).split('notAfter')[0]]
if not middle:
    raise SystemExit("api.github.com didn't send " + INTERMEDIATE)
ok, why = verify([d for _, d in certs], middle[0], chain)
if not ok:
    raise SystemExit('the intermediate does not chain to the roots: ' + why)
certs.append((INTERMEDIATE, middle[0]))

# and its ECDSA twin, as api.github.com sends it to a client that offers ECDSA:
# GitHub sends it in its chain anyway, but kept, as the RSA one is, in case it doesn't.
ECC_INTERMEDIATE = 'Sectigo Public Server Authentication CA DV E36'
shown = subprocess.run(['openssl', 's_client', '-connect', 'api.github.com:443', '-servername', 'api.github.com',
                        '-tls1_2', '-cipher', 'ECDHE-ECDSA-AES128-GCM-SHA256', '-showcerts'],
                       input=b'', capture_output=True).stdout.decode()
chain = [ssl.PEM_cert_to_DER_cert('-----BEGIN CERTIFICATE-----' + part.split('-----END CERTIFICATE-----')[0] +
                                  '-----END CERTIFICATE-----\n')
         for part in shown.split('-----BEGIN CERTIFICATE-----')[1:]]
middle = [der for der in chain if ('CN=' + ECC_INTERMEDIATE) in subject(der).split('notAfter')[0]]
if not middle:
    raise SystemExit("api.github.com didn't send " + ECC_INTERMEDIATE)
ok, why = verify([d for _, d in certs], middle[0], chain)
if not ok:
    raise SystemExit('the ECDSA intermediate does not chain to the roots: ' + why)
certs.append((ECC_INTERMEDIATE, middle[0]))
# and the root it's signed by, as Root R46 is there for DV R36: a strict check
# (OpenSSL's) wants a trusted intermediate's own issuer in the list too. Windows
# hasn't fetched it, so it comes from Sectigo, kept only if it's self-signed
# and DV E36 (from GitHub's chain, checked above) verifies against it alone.
e46 = der_of(urllib.request.urlopen('http://crt.sectigo.com/SectigoPublicServerAuthenticationRootE46.crt',
                                    timeout=20).read())
for label, roots, leaf in (('self-signed', [e46], e46), ('the issuer of ' + ECC_INTERMEDIATE, [e46], middle[0])):
    ok, why = verify(roots, leaf)
    if not ok:
        raise SystemExit('Sectigo Public Server Authentication Root E46 is not ' + label + ': ' + why)
certs.append(('Sectigo Public Server Authentication Root E46 (the issuer of DV E36)', e46))

# Let's Encrypt's Generation Y: since late 2026 raw.githubusercontent.com and the
# release files are signed by YR1 (or YR2, YR3) under Root YR, which ISRG Root X1
# cross-signs. Kept too, in case a server leaves part of its chain out.
x1 = found['96bcec06264976f37460779acf28c5a7cfe8a3c0aae11a8ffcee05c0bddf08c6']
LETS_ENCRYPT = [('yr', 'ISRG Root YR, cross-signed by ISRG Root X1')] + \
    [('yr%d' % n, "Let's Encrypt YR%d (raw.githubusercontent.com and the release files)" % n) for n in (1, 2, 3)]
fetched = {}
for name, note in LETS_ENCRYPT:
    fetched[name] = der_of(urllib.request.urlopen('http://%s.i.lencr.org/' % name, timeout=20).read())
for name, note in LETS_ENCRYPT:
    ok, why = verify([x1], fetched[name], [] if name == 'yr' else [fetched['yr']])
    if not ok:
        raise SystemExit(note + ' does not chain to ISRG Root X1: ' + why)
    certs.append((note, fetched[name]))

# every host, with only this list
with tempfile.TemporaryDirectory() as tmp:
    bundle = os.path.join(tmp, 'bundle.pem')
    open(bundle, 'w').write(''.join(pem_of(d) for _, d in certs))
    for host in HOSTS:
        for label, extra in (('TLS 1.3', ['-tls1_3']),
                             ('TLS 1.2 RSA', ['-tls1_2', '-cipher', 'ECDHE-RSA-AES128-GCM-SHA256:AES128-GCM-SHA256']),
                             ('TLS 1.2 ECDSA', ['-tls1_2', '-cipher', 'ECDHE-ECDSA-AES128-GCM-SHA256'])):
            out = subprocess.run(['openssl', 's_client', '-connect', host + ':443', '-servername', host,
                                  '-no-CApath', '-no-CAstore', '-CAfile', bundle, '-verify_return_error'] + extra,
                                 input=b'', capture_output=True, timeout=30).stdout.decode(errors='replace')
            if 'Cipher is (NONE)' in out or 'Cipher is' not in out:
                if 'Verification error' in out or 'verify error' in out:
                    raise SystemExit('%s (%s) does not verify with the list' % (host, label))
                print('%-40s %-14s not offered' % (host, label))
                continue
            if 'Verify return code: 0 (ok)' not in out:
                raise SystemExit('%s (%s) does not verify with the list' % (host, label))
            print('%-40s %-14s ok' % (host, label))

lines = ['// Made by make_ca_certs.py: the certificate authorities trusted for GitHub and Google Fonts,',
         '// the only ones the installer trusts. Public certificates, as one PEM bundle.',
         '#ifndef CA_CERTS_H', '#define CA_CERTS_H', '', '#define CA_CERT_COUNT %d' % len(certs), '',
         'static const char ca_bundle[] =']
for note, der in certs:
    lines.append('\t// ' + note)
    lines.append('\t// ' + subject(der))
    for row in pem_of(der).strip().splitlines():
        lines.append(chr(9) + chr(34) + row + chr(92) + "n" + chr(34))  # a tab and the row as C text
lines[-1] += ';'
lines += ['', '#endif', '']
open(os.path.join(HERE, 'ca_certs.h'), 'w', encoding='utf-8', newline='\n').write('\n'.join(lines))
for note, der in certs:
    print(len(der), 'bytes:', note)
