//! FM-1 Dock ABI 2, plain deploy area only. Field layout per Joakim Eriksson's
//! fm1-dock hb_module.h, dock.c and tools/hbmod.py (GPL-3.0-only).
use super::*;
const FLASH: usize = 1 << 20;
const A: usize = 0x93000;
const B: usize = 0x94000;
const LO: usize = 0x96000;
const HI: usize = 0xe0000;
const XIP: usize = 0x02000000 - 0x4000;
const TABLE: u32 = 0x54444248;
fn word(buf: &[u8], i: usize) -> u32 {
    u32::from_le_bytes(buf[i..i + 4].try_into().unwrap())
}
fn put(buf: &mut [u8], i: usize, v: u32) {
    buf[i..i + 4].copy_from_slice(&v.to_le_bytes());
}
fn crc(parts: &[&[u8]]) -> u32 {
    let mut c = !0u32;
    for &part in parts {
        for b in part {
            c ^= *b as u32;
            for _ in 0..8 {
                c = (c >> 1) ^ (0xedb88320 & 0u32.wrapping_sub(c & 1))
            }
        }
    }
    !c
}
fn directory(f: &[u8]) -> Result<(u32, Vec<u8>, usize), i32> {
    let mut latest = 0;
    let mut table = vec![];
    let mut dst = A;
    for offset in [A, B] {
        let d = &f[offset..offset + 4096];
        if d.iter().all(|v| *v == 255) {
            continue;
        }
        let n = word(d, 8) as usize;
        if word(d, 0) != TABLE || n > 32 || crc(&[&d[4..12], &d[16..16 + 16 * n]]) != word(d, 12) {
            return Err(2);
        }
        if word(d, 4) > latest {
            latest = word(d, 4);
            dst = if offset == A { B } else { A };
            table = d[16..16 + 16 * n].to_vec();
        }
    }
    Ok((latest, table, dst))
}

// Only deployed modules in the plain area belong to the manager. Never
// compact built-ins, settings, preset banks or unsupported slot layouts.
fn entries(f: &[u8]) -> Result<Vec<&[u8]>, i32> {
    let (_, table, _) = directory(f)?;
    let mut modules = Vec::new();
    let mut occupied = [false; (HI - LO) / 4096];
    for slot in table.chunks_exact(16) {
        let addr = (word(slot, 4) as usize).checked_sub(XIP).ok_or(2)?;
        let len = word(slot, 8) as usize;
        if word(slot, 0) != 0x544f4c53
            || addr < LO
            || addr % 4096 != 0
            || len < 256
            || addr + len > HI
        {
            return Err(2);
        }
        for block in (addr - LO) / 4096..(addr - LO + len + 4095) / 4096 {
            if occupied[block] {
                return Err(2);
            }
            occupied[block] = true;
        }
        let raw = &f[addr..addr + len];
        if word(raw, 76) != word(slot, 12) || raw[12] == 0 || !raw[12..36].contains(&0) {
            return Err(2);
        }
        validate(raw).map_err(|_| 2)?;
        modules.push(raw);
    }
    Ok(modules)
}

#[repr(C)]
pub struct Slot {
    name: [u8; 24],
    version: u32,
    size: u32,
    flags: u32,
}
#[no_mangle]
pub unsafe extern "C" fn scfm_slots(f: *const u8, out: *mut Slot) -> i32 {
    catch_unwind(|| {
        let Ok(all) = entries(std::slice::from_raw_parts(f, FLASH)) else {
            return -1;
        };
        for (i, b) in all.iter().enumerate() {
            out.add(i).write(Slot {
                name: b[12..36].try_into().unwrap(),
                version: word(b, 36),
                size: b.len() as u32,
                flags: word(b, 8),
            });
        }
        all.len() as i32
    })
    .unwrap_or(-1)
}

fn change(f: &mut [u8], name: &[u8], replacement: Option<&[u8]>) -> Result<(), i32> {
    let modules = entries(f)?;
    if !modules.iter().any(|b| &b[12..36] == name) {
        return Err(2);
    }
    if let Some(b) = replacement {
        validate(b)?;
        if &b[12..36] != name {
            return Err(5);
        }
    }
    let mut next = f.to_vec();
    next[A..B + 4096].fill(255);
    next[LO..HI].fill(255);
    for b in modules {
        if &b[12..36] == name {
            if let Some(new) = replacement {
                install(&mut next, new)?;
            }
        } else {
            install(&mut next, b)?;
        }
    }
    f.copy_from_slice(&next);
    Ok(())
}
#[no_mangle]
pub unsafe extern "C" fn scfm_change(
    f: *mut u8,
    name: *const u8,
    data: *const u8,
    len: usize,
) -> i32 {
    catch_unwind(|| {
        let replacement = if data.is_null() {
            None
        } else {
            Some(std::slice::from_raw_parts(data, len))
        };
        change(
            std::slice::from_raw_parts_mut(f, FLASH),
            std::slice::from_raw_parts(name, 24),
            replacement,
        )
        .err()
        .unwrap_or(0)
    })
    .unwrap_or(1)
}
fn validate(raw: &[u8]) -> Result<(usize, usize, usize, usize), i32> {
    if raw.len() < 256
        || word(raw, 0) != 0x52425248
        || word(raw, 4) != 2
        || word(raw, 8) & 0x100 != 0
    {
        return Err(1);
    }
    let count = word(raw, 68) as usize;
    let extra = if word(raw, 8) & 0x10000 != 0 {
        word(raw, 72) & 65535
    } else {
        0
    };
    let end = 80 + 4 * (count + extra as usize);
    let start = (end + 255) & !255;
    let size = start + word(raw, 40) as usize + word(raw, 44) as usize + word(raw, 52) as usize;
    if size != raw.len() || crc(&[&raw[..76], &raw[80..end], &raw[start..]]) != word(raw, 76) {
        return Err(1);
    }
    if raw[12] == 0 || !raw[12..36].contains(&0) {
        return Err(1);
    }
    Ok((count, end, start, size))
}
fn install(f: &mut [u8], raw: &[u8]) -> Result<(), i32> {
    let (count, end, start, size) = validate(raw)?;
    let (latest, mut table, dst) = directory(f)?;
    let mut at = LO;
    for slot in table.chunks_exact(16) {
        let addr = (word(slot, 4) as usize).checked_sub(XIP).ok_or(2)?;
        let len = word(slot, 8) as usize;
        if addr < LO || len < 80 || addr + len > HI {
            return Err(2);
        }
        if f[addr + 12..addr + 36] == raw[12..36] {
            return Err(3);
        }
        at = at.max((addr + len + 4095) & !4095);
    }
    if at + size > HI || table.len() >= 512 {
        return Err(4);
    }
    let mut file = raw.to_vec();
    let base = (XIP + at + start) as u32;
    let delta = base.wrapping_sub(word(raw, 64));
    put(&mut file, 64, base);
    for i in 0..count {
        let off = start + word(raw, 80 + i * 4) as usize;
        if off + 4 > size {
            return Err(1);
        }
        put(&mut file, off, word(raw, off).wrapping_add(delta));
    }
    let sum = crc(&[&file[..76], &file[80..end], &file[start..]]);
    put(&mut file, 76, sum);
    for v in [0x544f4c53, (XIP + at) as u32, size as u32, sum] {
        table.extend(v.to_le_bytes())
    }
    let mut header = [255u8; 4096];
    put(&mut header, 0, TABLE);
    put(&mut header, 4, latest.checked_add(1).ok_or(2)?);
    put(&mut header, 8, (table.len() / 16) as u32);
    let check = crc(&[&header[4..12], &table]);
    put(&mut header, 12, check);
    header[16..16 + table.len()].copy_from_slice(&table);
    f[dst..dst + 4096].copy_from_slice(&header);
    f[at..at + size].copy_from_slice(&file);
    Ok(())
}
#[no_mangle]
pub unsafe extern "C" fn scfm_install(f: *mut u8, data: *const u8, len: usize) -> i32 {
    catch_unwind(|| {
        install(
            std::slice::from_raw_parts_mut(f, FLASH),
            std::slice::from_raw_parts(data, len),
        )
        .err()
        .unwrap_or(0)
    })
    .unwrap_or(1)
}
#[no_mangle]
pub unsafe extern "C" fn scfm_flash(m: &Machine, f: *mut u8) -> bool {
    if m.soc.flash.busy() || m.soc.flash.mem.len() != FLASH {
        return false;
    }
    std::ptr::copy_nonoverlapping(m.soc.flash.mem.as_ptr(), f, FLASH);
    true
}
#[no_mangle]
pub unsafe extern "C" fn scfm_restore(m: &mut Machine, f: *const u8) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let sectors: Vec<_> = std::slice::from_raw_parts(f, FLASH)
            .chunks_exact(4096)
            .enumerate()
            .filter(|(i, b)| m.soc.flash.mem[i * 4096..(i + 1) * 4096] != **b)
            .map(|(i, b)| ((i * 4096) as u32, b))
            .collect();
        m.restore_sectors(&sectors).is_ok()
    }))
    .unwrap_or(false)
}
#[no_mangle]
pub unsafe extern "C" fn scfm_select(m: &mut Machine, name: *const u8) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let payload = std::slice::from_raw_parts(name, 24);
        let mut bytes = vec![0xf0, 0x7d, 0x48, 0x42, 0x22, 1];
        let mut acc = 0u32;
        let mut bits = 0;
        for b in payload.iter().copied().chain(crc(&[payload]).to_le_bytes()) {
            acc |= (b as u32) << bits;
            bits += 8;
            while bits >= 7 {
                bytes.push((acc & 127) as u8);
                acc >>= 7;
                bits -= 7;
            }
        }
        if bits > 0 {
            bytes.push(acc as u8)
        }
        bytes.push(0xf7);
        for b in bytes {
            m.soc.periph.apply(&Action::Midi { b })
        }
        true
    }))
    .unwrap_or(false)
}
#[test]
fn dock_management() {
    let get = |name: &str| {
        if let Ok(root) = std::env::var("SC_DOCK_FIXTURES") {
            return std::fs::read(std::path::Path::new(&root).join(name)).unwrap();
        }
        // Minimal in-memory ABI fixtures exercise relocation without shipping a guest.
        let mut b = vec![0; 260];
        put(&mut b, 0, 0x52425248);
        put(&mut b, 4, 2);
        b[12..12 + name.len()].copy_from_slice(name.as_bytes());
        put(&mut b, 40, 4);
        put(&mut b, 68, 1);
        let sum = crc(&[&b[..76], &b[80..84], &b[256..]]);
        put(&mut b, 76, sum);
        b
    };
    let fm = get("fm6.dock");
    let arp = get("arp2600.dock");
    let mut flash = vec![255; FLASH];
    flash[0x95010] = 12;
    flash[0xf0000] = 88;
    install(&mut flash, &fm).unwrap();
    install(&mut flash, &arp).unwrap();
    assert_eq!(entries(&flash).unwrap().len(), 2);
    let before = flash.clone();
    assert_eq!(change(&mut flash, &fm[12..36], Some(&arp)), Err(5));
    assert_eq!(change(&mut flash, &fm[12..36], Some(&fm[..100])), Err(1));
    change(&mut flash, &fm[12..36], Some(&fm)).unwrap();
    assert_eq!(flash, before);
    change(&mut flash, &fm[12..36], None).unwrap();
    let mut expected = vec![255; FLASH];
    expected[0x95010] = 12;
    expected[0xf0000] = 88;
    install(&mut expected, &arp).unwrap();
    assert_eq!(flash, expected);
    change(&mut flash, &arp[12..36], None).unwrap();
    assert!(entries(&flash).unwrap().is_empty());
}
