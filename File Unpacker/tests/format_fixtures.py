"""Generate independent archive fixtures with Python and pinned libarchive samples."""
import binascii
import bz2
import gzip
import hashlib
import io
import lzma
import pathlib
import struct
import subprocess
import sys
import tarfile
import zipfile
import zlib
from compression import zstd

root = pathlib.Path.cwd() / 'archive_test_artifacts'
root.mkdir(exist_ok=True)
payload = b'Phoneway independent format fixture'
tar_buffer = io.BytesIO()
with tarfile.open(fileobj=tar_buffer, mode='w') as archive:
    entry = tarfile.TarInfo('nested/format.txt')
    entry.size = len(payload)
    archive.addfile(entry, io.BytesIO(payload))
tar_bytes = tar_buffer.getvalue()
for extension, compress in [('bz2', bz2.compress), ('xz', lzma.compress), ('zst', zstd.compress)]:
    (root / f'format.txt.{extension}').write_bytes(compress(payload))
    (root / f'format.tar.{extension}').write_bytes(compress(tar_bytes))
(root / 'format.tgz').write_bytes(gzip.compress(tar_bytes))
with zipfile.ZipFile(root / 'zip64.zip', 'w', allowZip64=True) as archive:
    with archive.open('zip64.txt', 'w', force_zip64=True) as output:
        output.write(payload)
upstream = pathlib.Path(sys.argv[2]) / 'libarchive' / 'test'
for name in ['test_read_format_7zip_copy.7z', 'test_read_format_7zip_lzma1_lzma2.7z', 'test_read_format_rar.rar', 'test_read_format_rar5_stored.rar', 'test_read_format_rar5_compressed.rar', 'test_read_format_7zip_encryption.7z', 'test_read_format_rar4_encrypted.rar', 'test_read_format_rar5_encrypted.rar']:
    data = (upstream / (name + '.uu')).read_bytes().splitlines()
    (root / name).write_bytes(b''.join(binascii.a2b_uu(line) for line in data[1:] if line not in (b'`', b'end', b' ')))
(root / 'rar5-reference.bin').write_bytes(b''.join(struct.pack('<I', max(0, k*k-3*k+1)) for k in range(1,301)))
block=4096
raw=bytes(range(256))*16
pattern=b'\x11\x22\x33\x44'
expanded=raw+pattern*(block//4)+bytes(block)
checksum=zlib.crc32(expanded)
sparse=struct.pack('<I4H4I',0xed26ff3a,1,0,28,12,block,3,4,checksum)
sparse+=struct.pack('<2H2I',0xcac1,0,1,12+block)+raw
sparse+=struct.pack('<2H2I',0xcac2,0,1,16)+pattern
sparse+=struct.pack('<2H2I',0xcac3,0,1,12)
sparse+=struct.pack('<2H2I',0xcac4,0,0,16)+struct.pack('<I',checksum)
(root/'android-sparse.img').write_bytes(sparse)
(root/'android-sparse-reference.bin').write_bytes(expanded)
(root/'android-damaged.img').write_bytes(sparse[:-1]+bytes([sparse[-1]^1]))
(root/'android-truncated.img').write_bytes(sparse[:-100])
(root/'unsupported.ofp').write_bytes(b'Unrecognized proprietary format fixture')
# Independent raw Android logical-partition fixture, AOSP liblp metadata 10.0.
def name36(name):
    return name.encode("ascii").ljust(36,b"\0")
def signed_blob(blob,offset):
    result=bytearray(blob)
    result[offset:offset+32]=bytes(32)
    result[offset:offset+32]=hashlib.sha256(result).digest()
    return result
def super_fixture(invalid_extent=False):
    size=65536
    geometry=signed_blob(struct.pack("<II32sIII",0x616c4467,52,bytes(32),4096,1,4096),8)
    system=struct.pack("<36sIIII",name36("system_a"),1,0,2,0)
    vendor=struct.pack("<36sIIII",name36("vendor_a"),1,2,1,0)
    extent_table=struct.pack("<QIQI",2,0,10000 if invalid_extent else 64,0)+struct.pack("<QIQI",1,1,0,0)+struct.pack("<QIQI",2,0,72,0)
    group=struct.pack("<36sIQ",name36("default"),0,0)
    device=struct.pack("<QIIQ36sI",64,4096,0,size,name36("super"),0)
    tables=system+vendor+extent_table+group+device
    descriptors=struct.pack("<12I",0,2,52,104,3,24,176,1,48,224,1,64)
    header=signed_blob(struct.pack("<IHHI32sI32s",0x414c5030,10,0,128,bytes(32),len(tables),hashlib.sha256(tables).digest())+descriptors,12)
    image=bytearray(size)
    image[4096:4096+len(geometry)]=geometry
    image[8192:8192+len(geometry)]=geometry
    metadata=header+tables
    image[12288:12288+len(metadata)]=metadata
    image[16384:16384+len(metadata)]=metadata
    image[32768:32768+1024]=bytes(range(256))*4
    image[36864:36864+1024]=b"V"*1024
    return image
image=super_fixture()
(root/"test-super.img").write_bytes(image)
(root/"super-system-reference.bin").write_bytes(bytes(range(256))*4+bytes(512))
(root/"super-vendor-reference.bin").write_bytes(b"V"*1024)
damaged=bytearray(image);damaged[12288+20]^=1
(root/"bad-super-metadata.img").write_bytes(damaged)
(root/"bad-super-extent.img").write_bytes(super_fixture(True))

# Independent protobuf wire fixture for AOSP full OTA major 2 / minor 0.
def varint(value):
    result=bytearray()
    while value>127:
        result.append((value&127)|128)
        value>>=7
    result.append(value)
    return bytes(result)
def integer(field,value):
    return varint(field<<3)+varint(value)
def message(field,value):
    return varint((field<<3)|2)+varint(len(value))+value
def extent(first,count):
    return integer(1,first)+integer(2,count)
def payload_fixture(minor=0,broken_extent=False,bad_partition_hash=False):
    raw=bytes(range(256))*16
    bz=b'Phoneway BZIP2 fixture'.ljust(4096,b'B')
    xz=b'Phoneway XZ fixture'.ljust(4096,b'X')
    zero=bytes(4096)
    image=raw+bz+xz+zero
    operations=[]
    blobs=bytearray()
    for index,kind,data in [(0,0,raw),(1,1,bz2.compress(bz)),(2,8,lzma.compress(xz,format=lzma.FORMAT_XZ,check=lzma.CHECK_CRC32)),(3,6,b'')]:
        op=integer(1,kind)
        if kind!=6:
            op+=integer(2,len(blobs))+integer(3,len(data))+message(8,hashlib.sha256(data).digest())
            blobs.extend(data)
        op+=message(6,extent(index+(1 if broken_extent and index==1 else 0),1))
        operations.append(message(8,op))
    info=integer(1,len(image))+message(2,bytes(32) if bad_partition_hash else hashlib.sha256(image).digest())
    partition=message(1,b'system')+message(7,info)+b''.join(operations)
    manifest=integer(3,4096)+integer(12,minor)+message(13,partition)
    header=b'CrAU'+struct.pack('>QQI',2,len(manifest),0)
    return header+manifest+bytes(blobs),image
payload,system=payload_fixture()
(root/"payload.bin").write_bytes(payload)
(root/"payload-system-reference.bin").write_bytes(system)
bad=bytearray(payload);bad[-1]^=1
(root/"payload-bad-operation.bin").write_bytes(bad)
(root/"payload-delta.bin").write_bytes(payload_fixture(minor=4)[0])
(root/"payload-bad-extent.bin").write_bytes(payload_fixture(broken_extent=True)[0])
(root/"payload-bad-partition.bin").write_bytes(payload_fixture(bad_partition_hash=True)[0])


# Independently generated Qualcomm-style OFP format fixtures.
# Random credentials apply solely to these synthetic test containers.
import secrets
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms
from cryptography.hazmat.decrepit.ciphers.modes import CFB

key, iv = secrets.token_bytes(16), secrets.token_bytes(16)
(root/'ofp-qc-test-credential.txt').write_text(f'qc:{key.hex()}:{iv.hex()}', encoding='ascii')
system = bytes(range(256))*1024 + b'OFP tail reference'
raw = b'Independent raw Firmware group'
(root/'ofp-system-reference.bin').write_bytes(system)
(root/'ofp-raw-reference.bin').write_bytes(raw)

def encrypt_cfb(data):
    cipher = Cipher(algorithms.AES(key), CFB(iv)).encryptor()
    return cipher.update(data) + cipher.finalize()

def qc_fixture(encrypted=True, bad_offset=False, bad_name=False, missing_hash=False, page=512):
    content = bytearray(page*2)
    def add(data, encrypted_prefix):
        sector = len(content)//page
        content.extend(encrypt_cfb(data[:encrypted_prefix]) + data[encrypted_prefix:] if encrypted and encrypted_prefix else data)
        content.extend(bytes(-len(content)%page))
        return sector
    system_sector = add(system, 0x40000)
    raw_sector = add(raw, 0)
    manifest_sector = len(content)//page
    def entry(path, data, sector, hash_value):
        metadata='Label="SYSTEM_A" StartAddr="0x100000000"' if path.endswith('.img') else 'StartAddr="invalid"'
        return f'<File {metadata} Path="{path}" FileOffsetInSrc="{sector}" SizeInByteInSrc="{len(data)}" SizeInSectorInSrc="{(len(data)+page-1)//page}" sha256="{hash_value}"/>'
    xml = ('<?xml version="1.0" encoding="UTF-8"?><OFP><Images>' +
           entry('../escape.img' if bad_name else 'ofp-system.img', system, 999999 if bad_offset else system_sector,
                 '' if missing_hash else hashlib.sha256(system).hexdigest()) +
           '</Images><Firmware>' +
           entry('ofp-raw.bin', raw, raw_sector, hashlib.sha256(raw).hexdigest()) +
           '</Firmware></OFP>').encode()
    content.extend(encrypt_cfb(xml) if encrypted else xml)
    content.extend(bytes(-len(content)%page))
    trailer = bytearray(page)
    struct.pack_into('<III', trailer, 0x10, 0x7cef, manifest_sector, len(xml))
    return bytes(content+trailer)

# Independent 512-byte OPS trailer with a compatible plaintext test manifest.
ops_data=b'Phoneway partition reference'
ops_xml=(f'<?xml version="1.0"?><Package><Firmware><File Label="BOOT_A" StartAddr="0x0" Path="boot-test.bin" FileOffsetInSrc="1" SizeInByteInSrc="{len(ops_data)}" SizeInSectorInSrc="1" sha256="{hashlib.sha256(ops_data).hexdigest()}"/></Firmware></Package>').encode()
ops_tail=bytearray(512)
struct.pack_into('<II',ops_tail,0,2,1)
struct.pack_into('<III',ops_tail,16,0x7cef,2,len(ops_xml))
ops_tail[44:51]=b'TEST_01'
ops=struct.pack('<I',0xed26ff3a)+bytes(508)+ops_data.ljust(512,b'\0')+ops_xml.ljust(512,b'\0')+ops_tail
(root/'test-plain.ops').write_bytes(ops)
(root/'test-opaque.ops').write_bytes(ops[:1024]+bytes(512)+ops_tail)
(root/'test-invalid.ops').write_bytes(ops[:-512]+bytes(512))
(root/'test-bad.ops').write_bytes(ops[:512]+b'X'+ops[513:])
encrypted = qc_fixture()
(root/'synthetic-qc.ofp').write_bytes(encrypted)
(root/'synthetic-plain.ofp').write_bytes(qc_fixture(False))
(root/'synthetic-qc-4096.ofp').write_bytes(qc_fixture(page=4096))
damaged = bytearray(encrypted)
damaged[1024+0x40000] ^= 1
(root/'synthetic-damaged.ofp').write_bytes(damaged)
(root/'synthetic-bad-offset.ofp').write_bytes(qc_fixture(False, bad_offset=True))
(root/'synthetic-bad-name.ofp').write_bytes(qc_fixture(False, bad_name=True))
(root/'synthetic-missing-hash.ofp').write_bytes(qc_fixture(False, missing_hash=True))
with zipfile.ZipFile(root/'ofp-wrapper.ofp', 'w', compression=zipfile.ZIP_DEFLATED) as wrapper:
    wrapper.writestr('ofp-wrapper.txt', b'Independent OFP ZIP wrapper')

raise SystemExit(subprocess.run([sys.argv[1]], check=False).returncode)
