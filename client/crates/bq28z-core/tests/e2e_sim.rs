use bq28z_core::{
    parse_flashstream, srec_to_flashstream, Bq28zClient, PipeTransport, ProfileRegistry, SrecImage,
};
use std::process::{Command, Stdio};

fn build_synthetic_srec() -> SrecImage {
    let mut img = SrecImage::new();
    img.header = Some("synthetic.bq28z610.v017".into());
    img.entry_point = Some(0x100000);
    for i in 0..256u32 {
        img.memory
            .insert(0x004000 + i, (i.wrapping_mul(7) ^ 0x33) as u8);
    }
    for i in 0..512u32 {
        img.memory
            .insert(0x100000 + i, (i.wrapping_mul(13) ^ 0xA5) as u8);
    }
    img.memory.insert(0x140000, 0xAF);
    img.memory.insert(0x140001, 0x5A);
    for i in 2..64u32 {
        img.memory
            .insert(0x140000 + i, (i as u8).wrapping_add(0x20));
    }
    img
}

#[test]
fn srec_flashstream_conversion_and_validation() {
    let reg = ProfileRegistry::builtin().unwrap();
    let prof = reg.default_profile().unwrap();
    let img = build_synthetic_srec();
    let fs_text = srec_to_flashstream(&img, prof).unwrap();
    let ops = parse_flashstream(&fs_text).unwrap();
    assert!(!ops.is_empty());
    let encoded = img.encode(16);
    let reparsed = SrecImage::parse(&encoded).unwrap();
    assert_eq!(img.memory, reparsed.memory);
}

#[test]
fn e2e_dual_end_c_host_sim() {
    let Some(sim_bin) = std::env::var_os("BQ28Z_HOST_SIM_BIN") else {
        if std::env::var_os("CI").is_some() {
            panic!("BQ28Z_HOST_SIM_BIN must be set in CI to run dual-end E2E tests");
        }
        return;
    };
    let mut child = Command::new(sim_bin)
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .spawn()
        .expect("spawn bq28z_host_sim");

    let stdin = child.stdin.take().unwrap();
    let stdout = child.stdout.take().unwrap();
    let transport = PipeTransport::new(stdout, stdin);
    let mut client = Bq28zClient::with_default_profile(transport).unwrap();

    // PING works before handshake; GET_INFO must fail with NO_SESSION (-17)
    let ping = client.ping().unwrap();
    assert_eq!(ping.device_type, 0x2610);
    assert_eq!(ping.fw_version, 0x0017);
    assert!(client.get_info().is_err());

    // Handshake activates session and claims shared arena
    let hs = client.handshake(0xFF, 320).unwrap();
    assert!(hs.active_caps != 0);
    assert_eq!(hs.negotiated_max_payload, 320);
    assert!(hs.arena_bytes_claimed > 0);

    let info = client.get_info().unwrap();
    assert_eq!(info.voltage_mv, 7840);
    assert_eq!(info.rsoc_pct, 78);

    let ext = client.get_ext_status().unwrap();
    assert_eq!(ext.sec_state, 3);
    assert_eq!(ext.device_name, "bq28z610");

    // Writing DF while SEALED must be rejected
    assert!(client.write_df(0x4240, &[0x01, 0x00]).is_err());

    let sec = client.unlock(0x1234_5678, Some(0x9ABC_DEF0)).unwrap();
    assert_eq!(sec, 1);

    client.set_param("cycle_count", 88).unwrap();
    let cc = client.read_df(0x4240, 2).unwrap();
    assert_eq!(u16::from_le_bytes([cc[0], cc[1]]), 88);

    client.write_df(0x4240, &99u16.to_le_bytes()).unwrap();
    let cc2 = client.read_df(0x4240, 2).unwrap();
    assert_eq!(u16::from_le_bytes([cc2[0], cc2[1]]), 99);

    let synth = build_synthetic_srec();
    client.flash_srec(&synth, true, |_, _| {}).unwrap();
    let dumped = client.dump_srec(|_, _| {}).unwrap();
    for (&addr, &expected) in &synth.memory {
        assert_eq!(dumped.memory.get(&addr).copied(), Some(expected));
    }

    assert!(!client.bus_recover(true).unwrap());
    client.reset().unwrap();
    client.seal().unwrap();
    assert_eq!(client.get_ext_status().unwrap().sec_state, 3);

    // Disconnect releases session; subsequent GET_INFO must fail again
    client.disconnect().unwrap();
    assert!(client.get_info().is_err());

    let _ = child.kill();
    let _ = child.wait();
}
