use rompatcher_core::{PatchFormat, PatchType, Result};
use rompatcher_formats::{bps::BpsPatcher, detect_format, ebp::EbpPatcher, ips::IpsPatcher, ups::UpsPatcher};
use std::{env, fs, io::{self, BufRead}, time::Instant};

fn apply<P: PatchFormat>(p: P, source: &[u8], patch: &[u8]) -> Result<Vec<u8>> {
    // IPS apply parses and bounds-checks each record. UPS and BPS have patch CRCs.
    if !patch.starts_with(b"PATCH") { P::validate(patch)?; }
    if patch.starts_with(b"UPS1") { P::verify(source, patch, None)?; }
    let mut out = source.to_vec();
    p.apply(&mut out, patch)?;
    P::verify(source, patch, Some(&out))?;
    Ok(out)
}

fn main() {
    let inputs: Vec<_> = env::args().skip(1).map(|p| fs::read(p).unwrap()).collect();
    let (source, patch, expected) = (&inputs[0], &inputs[1], &inputs[2]);
    for _ in io::stdin().lock().lines().map_while(std::result::Result::ok) {
        let begin = Instant::now();
        let out = match detect_format(patch) {
            // Auto-detection can classify an IPS literal containing the EBP marker as EBP.
            Some(PatchType::Ebp) => apply(EbpPatcher, source, patch),
            Some(PatchType::Ips) => apply(IpsPatcher, source, patch),
            Some(PatchType::Ups) => apply(UpsPatcher, source, patch),
            Some(PatchType::Bps) => apply(BpsPatcher, source, patch),
            _ => { println!("reject"); continue; }
        };
        let ns = begin.elapsed().as_nanos();
        match out {
            Ok(bytes) if bytes == *expected => println!("{ns}"),
            Ok(_) => println!("wrong"),
            Err(_) => println!("reject")
        }
    }
}
