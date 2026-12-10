//! The exe mapped at its base (load.py `image`): headers and each section's raw data at its virtual address, the
//! rest zero. The loaders read tables from it (the asset-name functions at 1408E7840, the size handlers).

pub struct Image {
    pub base: u64,
    pub bytes: Vec<u8>,
}

impl Image {
    pub fn parse(raw: &[u8]) -> Result<Image, String> {
        let u16_at = |o: usize| -> Result<u16, String> {
            raw.get(o..o + 2).map(|b| u16::from_le_bytes(b.try_into().unwrap())).ok_or("truncated PE".into())
        };
        let u32_at = |o: usize| -> Result<u32, String> {
            raw.get(o..o + 4).map(|b| u32::from_le_bytes(b.try_into().unwrap())).ok_or("truncated PE".into())
        };
        if raw.get(..2) != Some(b"MZ") {
            return Err("not an MZ executable".into());
        }
        let pe = u32_at(0x3C)? as usize;
        if raw.get(pe..pe + 4) != Some(b"PE\0\0") {
            return Err("no PE signature".into());
        }
        let sections = u16_at(pe + 6)? as usize;
        let opt_size = u16_at(pe + 20)? as usize;
        let opt = pe + 24;
        if u16_at(opt)? != 0x20B {
            return Err("not a PE32+ (x64) image".into());
        }
        let base = u64::from_le_bytes(raw[opt + 24..opt + 32].try_into().unwrap());
        let size_of_image = u32_at(opt + 56)? as usize;
        let size_of_headers = u32_at(opt + 60)? as usize;
        let mut bytes = vec![0u8; size_of_image];
        let h = size_of_headers.min(raw.len()).min(size_of_image);
        bytes[..h].copy_from_slice(&raw[..h]);
        let table = opt + opt_size;
        for i in 0..sections {
            let s = table + 40 * i;
            let vsize = u32_at(s + 8)? as usize;
            let va = u32_at(s + 12)? as usize;
            let rsize = u32_at(s + 16)? as usize;
            let rptr = u32_at(s + 20)? as usize;
            let n = rsize.min(vsize);
            let src = raw.get(rptr..rptr + n).ok_or("section past the end of the file")?;
            bytes.get_mut(va..va + n).ok_or("section past SizeOfImage")?.copy_from_slice(src);
        }
        Ok(Image { base, bytes })
    }

    /// Initial contents of the memory page at `page` (`size` bytes), or None outside the image.
    pub fn page(&self, page: u64, size: usize) -> Option<Vec<u8>> {
        let o = page.checked_sub(self.base)? as usize;
        if o >= self.bytes.len() {
            return None;
        }
        let mut v = self.bytes[o..(o + size).min(self.bytes.len())].to_vec();
        v.resize(size, 0);
        Some(v)
    }
}
