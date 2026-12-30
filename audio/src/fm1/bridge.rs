//! All machine calls belong to one worker. Never unwind across Rack's ABI.
mod dock;
use fm1_soc::{
    machine::{Machine, Options},
    Action, Board,
};
use std::panic::{catch_unwind, AssertUnwindSafe};

#[no_mangle]
pub unsafe extern "C" fn scfm_boot(bytes: *const u8, len: usize) -> *mut Machine {
    catch_unwind(|| {
        let stock =
            fm1_soc::stock_from_package(std::slice::from_raw_parts(bytes, len), None).ok()?;
        let m = Machine::from_stock(
            stock,
            &Options {
                jit: true,
                ..Default::default()
            },
        );
        (m.soc.board == Board::Fm1).then(|| Box::into_raw(Box::new(m)))
    })
    .ok()
    .flatten()
    .unwrap_or(std::ptr::null_mut())
}
#[no_mangle]
pub unsafe extern "C" fn scfm_free(m: *mut Machine) {
    if !m.is_null() {
        drop(Box::from_raw(m))
    }
}
#[no_mangle]
pub unsafe extern "C" fn scfm_event(m: &mut Machine, kind: u8, a: u8, b: i8) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let p = &mut m.soc.periph;
        match kind {
            1 => p.apply(&Action::Key {
                id: a,
                down: b != 0,
            }),
            2 => p.apply(&Action::Enc {
                enc: a,
                clicks: b as i32,
            }),
            _ => {
                let n = if kind >= 0xf8 {
                    1
                } else if kind & 0xe0 == 0xc0 {
                    2
                } else {
                    3
                };
                for byte in [kind, a, b as u8].into_iter().take(n) {
                    p.apply(&Action::Midi { b: byte })
                }
            }
        }
    }))
    .is_ok()
}
// Pointers are valid until the next machine call. Return stereo frame count.
#[no_mangle]
pub unsafe extern "C" fn scfm_step(
    m: &mut Machine,
    audio: *mut *const i16,
    lcd: *mut *const u16,
) -> i32 {
    catch_unwind(AssertUnwindSafe(|| {
        m.soc.periph.audio.clear();
        if m.run(20_000).is_err() {
            return -1;
        }
        *audio = m.soc.periph.audio.as_ptr();
        *lcd = m.soc.lcd.fb.as_ptr();
        (m.soc.periph.audio.len() / 2) as i32
    }))
    .unwrap_or(-1)
}

#[test]
fn dock_smoke() {
    let pkg = std::fs::read(std::env::var("FM1_TEST_PACKAGE").unwrap()).unwrap();
    unsafe {
        let m = scfm_boot(pkg.as_ptr(), pkg.len());
        assert!(!m.is_null());
        let (mut audio, mut lcd) = (std::ptr::null(), std::ptr::null());
        let mut frames = 0;
        let mut peak = 0;
        for _ in 0..150000 {
            let n = scfm_step(&mut *m, &mut audio, &mut lcd);
            assert!(n >= 0);
            if frames < 88200 && frames + n >= 88200 {
                assert!(scfm_event(&mut *m, 0x90, 60, 110));
            }
            if frames >= 88200 {
                for sample in std::slice::from_raw_parts(audio, 2 * n as usize) {
                    peak = peak.max(sample.unsigned_abs())
                }
            }
            frames += n;
            if frames > 132300 {
                break;
            }
        }
        let pixels = std::slice::from_raw_parts(lcd, 57600);
        let lit = pixels.iter().filter(|v| **v != pixels[0]).count();
        println!("frames {frames} peak {peak} contrasting pixels {lit}");
        assert!(lit > 100 && peak > 100 && frames > 132300);
        scfm_free(m);
    }
}
