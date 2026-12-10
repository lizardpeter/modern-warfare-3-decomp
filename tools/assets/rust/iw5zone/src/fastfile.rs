//! IW5 Store fastfile containers (tools/assets/fastfile.py; docs/assets/zones.md has the format and the code each
//! rule comes from): a 0x15-byte header (`IWff0100`, version 1), a signed `IWffs100` header block, then groups of a
//! hash block and up to 256 data pieces of 0x2000 bytes, every one checked against its SHA-256. The data pieces in
//! order are one zlib stream; inflated, it is the zone: the XFile header (0x2C bytes), then the XAssetList and the
//! assets.
//!
//! Single player (iw5sp_ship) ships its zones unsigned (`IWffu100`): its DB_LoadXFile (14008E700) inflates
//! everything after the 0x15-byte header as one zlib stream, with no hash blocks ([`read_zone_build`]).

use std::fmt;

use sha2::{Digest, Sha256};

pub const MAGIC: &[u8; 8] = b"IWff0100";
pub const MAGIC_UNSIGNED: &[u8; 8] = b"IWffu100";
pub const MAGIC_SIGNED_HEADER: &[u8; 8] = b"IWffs100";
pub const VERSION: u32 = 1;
pub const HEADER_SIZE: usize = 0x15;
pub const PIECE: usize = 0x2000;
pub const HASHES_PER_BLOCK: usize = 0x100;
const SIG_HASH_AT: usize = 0x0C;
const NAME_AT: usize = 0x12C;
const NAME_END_AT: usize = 0x14B;
const MASTER_HASHES_AT: usize = 0x150;
const SIGNED_END: usize = 0x1FD0;
pub const XFILE_SIZE: usize = 0x2C;
pub const XFILE_BLOCKS: usize = 9;

#[derive(Debug)]
pub struct Error(pub String);

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        f.write_str(&self.0)
    }
}

impl std::error::Error for Error {}

fn err<T>(msg: impl Into<String>) -> Result<T, Error> {
    Err(Error(msg.into()))
}

pub struct Header {
    pub allow_online_update: u8,
    pub filetime: u64,
    /// the zone name the signed header carries
    pub name: String,
}

/// The XFile: the size of what follows, the external size, the nine block sizes.
pub struct XFile {
    pub size: u32,
    pub external_size: u32,
    pub block_size: [u32; XFILE_BLOCKS],
}

fn u32le(b: &[u8], at: usize) -> u32 {
    u32::from_le_bytes(b[at..at + 4].try_into().unwrap())
}

pub fn parse_xfile(data: &[u8]) -> XFile {
    XFile {
        size: u32le(data, 0),
        external_size: u32le(data, 4),
        block_size: std::array::from_fn(|k| u32le(data, 8 + 4 * k)),
    }
}

/// Read a fastfile as a build reads it (fastfile.py `read_zone`): multiplayer's signed zones ([`read_zone`]),
/// single player's unsigned ones. Single player's signed-block layer is not checked, so a signed zone with
/// "iw5sp_ship" is an error.
pub fn read_zone_build(raw: &[u8], zone_name: Option<&str>, build: &str) -> Result<(Header, Vec<u8>), Error> {
    if build != "iw5sp_ship" {
        return read_zone(raw, zone_name);
    }
    if raw.len() < HEADER_SIZE {
        return err("file shorter than the 0x15-byte header");
    }
    if &raw[..8] == MAGIC {
        return err("a signed zone: iw5sp_ship's signed-block layer is not checked (its zones are unsigned)");
    }
    if &raw[..8] != MAGIC_UNSIGNED {
        return err(format!("not an IW5 fastfile: magic {:02x?}", &raw[..8]));
    }
    let version = u32le(raw, 8);
    if version != VERSION {
        return err(format!("version {version}, expected {VERSION}"));
    }
    let header = Header {
        allow_online_update: raw[12],
        filetime: u64::from_le_bytes(raw[13..21].try_into().unwrap()),
        name: String::new(),
    };
    let data = inflate_whole(&raw[HEADER_SIZE..])?;
    checked_xfile(&data)?;
    Ok((header, data))
}

/// One zlib stream that must end exactly at the end of the input.
fn inflate_whole(input: &[u8]) -> Result<Vec<u8>, Error> {
    use miniz_oxide::inflate::stream::{InflateState, inflate};
    use miniz_oxide::{DataFormat, MZFlush, MZStatus};
    let mut st = InflateState::new_boxed(DataFormat::Zlib);
    let (mut out, mut at) = (Vec::new(), 0usize);
    let mut buf = vec![0u8; 1 << 20];
    loop {
        let r = inflate(&mut st, &input[at..], &mut buf, MZFlush::None);
        at += r.bytes_consumed;
        out.extend_from_slice(&buf[..r.bytes_written]);
        match r.status {
            Ok(MZStatus::StreamEnd) => break,
            Ok(_) if r.bytes_consumed == 0 && r.bytes_written == 0 => return err("zlib stream does not end"),
            Ok(_) => {}
            Err(e) => return err(format!("inflate: {e:?}")),
        }
    }
    if at != input.len() {
        return err(format!("{} bytes after the zlib stream", input.len() - at));
    }
    Ok(out)
}

fn checked_xfile(data: &[u8]) -> Result<(), Error> {
    if data.len() < XFILE_SIZE {
        return err("zone data shorter than the XFile header");
    }
    let x = parse_xfile(data);
    if x.size as usize != data.len() - XFILE_SIZE {
        return err(format!("XFile.size {} but {} bytes follow it", x.size, data.len() - XFILE_SIZE));
    }
    Ok(())
}

/// Read a whole fastfile: the header, every hash checked, the zone data inflated and its XFile size checked.
/// `zone_name`, when given, must be the name the zone was signed for.
pub fn read_zone(raw: &[u8], zone_name: Option<&str>) -> Result<(Header, Vec<u8>), Error> {
    if raw.len() < HEADER_SIZE + PIECE {
        return err("file shorter than the header and the signed header block");
    }
    let magic = &raw[..8];
    if magic == MAGIC_UNSIGNED {
        return err("IWffu100: the Store multiplayer build refuses unsigned fastfiles (1400F5230: 'file not supported')");
    }
    if magic != MAGIC {
        return err(format!("not an IW5 fastfile: magic {magic:02x?}"));
    }
    let version = u32le(raw, 8);
    if version != VERSION {
        return err(format!("version {version}, expected {VERSION}"));
    }
    let allow_online_update = raw[12];
    let filetime = u64::from_le_bytes(raw[13..21].try_into().unwrap());
    let block = &raw[HEADER_SIZE..HEADER_SIZE + PIECE];
    if &block[..8] != MAGIC_SIGNED_HEADER {
        return err("no IWffs100 header block");
    }
    if block[NAME_END_AT] != 0 {
        return err("zone name in the signed header is not terminated");
    }
    if Sha256::digest(&block[NAME_AT..SIGNED_END]).as_slice() != &block[SIG_HASH_AT..SIG_HASH_AT + 32] {
        return err("signed header: SHA-256 of the header tail does not match");
    }
    let name_bytes = &block[NAME_AT..NAME_AT + 0x20];
    let name: String = name_bytes.iter().take_while(|&&c| c != 0).map(|&c| c as char).collect();
    if let Some(want) = zone_name {
        if name != want {
            return err(format!("signed for zone {name:?}, loaded as {want:?}"));
        }
    }
    let master = &block[MASTER_HASHES_AT..SIGNED_END];
    let mut pos = HEADER_SIZE + PIECE;
    let mut group = 0;
    let mut stream = Vec::with_capacity(raw.len());
    'outer: while pos < raw.len() {
        let hashes = raw.get(pos..pos + PIECE).ok_or_else(|| Error(format!("hash block {group} cut short")))?;
        let expect = master.get(group * 32..group * 32 + 32).ok_or_else(|| Error("too many hash blocks".into()))?;
        if Sha256::digest(hashes).as_slice() != expect {
            return err(format!("hash block {group} at {pos:#x} does not match the header"));
        }
        pos += PIECE;
        for k in 0..HASHES_PER_BLOCK {
            if pos >= raw.len() {
                break 'outer;
            }
            let piece = raw.get(pos..pos + PIECE).ok_or_else(|| Error(format!("data piece {group}.{k} cut short")))?;
            if Sha256::digest(piece).as_slice() != &hashes[k * 32..k * 32 + 32] {
                return err(format!("data piece {group}.{k} at {pos:#x} does not match its hash"));
            }
            stream.extend_from_slice(piece);
            pos += PIECE;
        }
        group += 1;
    }
    // one zlib stream; what follows its end in the last piece is padding
    let data = miniz_oxide::inflate::decompress_to_vec_zlib(&stream)
        .map_err(|e| Error(format!("inflate: {:?}", e.status)))?;
    if data.len() < XFILE_SIZE {
        return err("zone data shorter than the XFile header");
    }
    let x = parse_xfile(&data);
    if x.size as usize != data.len() - XFILE_SIZE {
        return err(format!("XFile.size {} but {} bytes follow it", x.size, data.len() - XFILE_SIZE));
    }
    Ok((Header { allow_online_update, filetime, name }, data))
}
