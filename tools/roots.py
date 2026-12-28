#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
"""roots.py <ca-bundle.crt> <src/roots.h> [name...]: who Proteus trusts to vouch for a web site.

The names below are picked out of a list of root certificates, like the one of
Mozilla that comes with curl or git. Only their name and public key go in."""
import base64
import datetime
import re
import sys

NAMES = '''
ISRG Root X1|ISRG Root X2
DigiCert Global Root G2|DigiCert Global Root G3
DigiCert TLS ECC P384 Root G5|DigiCert TLS RSA4096 Root G5
GTS Root R1|GTS Root R3|GTS Root R4
GlobalSign Root R46|GlobalSign Root E46
USERTrust RSA Certification Authority|USERTrust ECC Certification Authority
Sectigo Public Server Authentication Root R46|Sectigo Public Server Authentication Root E46
COMODO RSA Certification Authority|COMODO ECC Certification Authority
Amazon Root CA 1|Amazon Root CA 2|Amazon Root CA 3|Amazon Root CA 4
Starfield Services Root Certificate Authority - G2|Starfield Root Certificate Authority - G2
Go Daddy Root Certificate Authority - G2
SSL.com Root Certification Authority RSA|SSL.com Root Certification Authority ECC
SSL.com TLS RSA Root CA 2022|SSL.com TLS ECC Root CA 2022
Microsoft RSA Root Certificate Authority 2017|Microsoft ECC Root Certificate Authority 2017
'''
CURVES = {bytes.fromhex('2a8648ce3d030107'): 'BR_EC_secp256r1', bytes.fromhex('2b81040022'): 'BR_EC_secp384r1'}


def parts(data):
    """[(tag, all of it, what is in it)]"""
    out = []
    while data:
        size, at = data[1], 2
        if size & 128:
            at += size & 127
            size = int.from_bytes(data[2:at], 'big')
        out.append((data[0], data[:at + size], data[at:at + size]))
        data = data[at + size:]
    return out


def common_name(subject):
    for _, _, one in parts(parts(subject)[0][2]):
        kind, value = parts(parts(one)[0][2])
        if kind[2] == b'\x55\x04\x03':
            return value[2].decode()
    return ''


def array(name, data):
    lines = [''.join(f'0x{byte:02X},' for byte in data[i:i + 24]) for i in range(0, len(data), 24)]
    return f'static const unsigned char {name}[] = {{\n' + '\n'.join(lines) + '\n};\n'


def main():
    wanted = set(sys.argv[3:]) or {name.strip() for name in re.split(r'[|\n]', NAMES) if name.strip()}
    found = {}
    for text in re.findall(r'-----BEGIN CERTIFICATE-----(.*?)-----END', open(sys.argv[1], encoding='utf-8').read(), re.S):
        fields = parts(parts(parts(base64.b64decode(text))[0][2])[0][2])
        fields = fields[fields[0][0] == 0xA0:]
        name = common_name(fields[4][1])
        if name in wanted:
            assert name not in found, name
            found[name] = fields[4][1], fields[5][2]
    if wanted - set(found):
        sys.exit('not in there: ' + ', '.join(sorted(wanted - set(found))))
    arrays, rows = [], []
    for i, name in enumerate(sorted(found)):
        subject, key = found[name]
        kind, bits = parts(key)
        kind, bits = parts(kind[2]), bits[2][1:]
        arrays.append(array(f'ROOT_{i}_NAME', subject))
        head = f'\t/* {name} */\n\t{{ {{ (unsigned char *)ROOT_{i}_NAME, sizeof(ROOT_{i}_NAME) }}, BR_X509_TA_CA, '
        if kind[1][2] in CURVES:
            arrays.append(array(f'ROOT_{i}_KEY', bits))
            rows.append(head + f'{{ BR_KEYTYPE_EC, {{ .ec = {{ {CURVES[kind[1][2]]}, (unsigned char *)ROOT_{i}_KEY, sizeof(ROOT_{i}_KEY) }} }} }} }}')
        else:
            assert kind[0][2] == bytes.fromhex('2a864886f70d010101')
            number, power = (part[2].lstrip(b'\0') for part in parts(parts(bits)[0][2]))
            arrays += [array(f'ROOT_{i}_KEY', number), array(f'ROOT_{i}_POWER', power)]
            rows.append(head + f'{{ BR_KEYTYPE_RSA, {{ .rsa = {{ (unsigned char *)ROOT_{i}_KEY, sizeof(ROOT_{i}_KEY), '
                        f'(unsigned char *)ROOT_{i}_POWER, sizeof(ROOT_{i}_POWER) }} }} }} }}')
    today = datetime.date.today()
    with open(sys.argv[2], 'w', newline='\n') as out:
        out.write('/* made by tools/roots.py, dont change it by hand */\n\n'
                  f'/* {today}, in days since the year 0 */\n#define ROOTS_DAY {today.toordinal() + 365}\n\n'
                  + ''.join(arrays) + '\nstatic const br_x509_trust_anchor ROOTS[] = {\n' + ',\n'.join(rows) + '\n};\n')


main()
