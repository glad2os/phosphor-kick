use std::{env, fs, path::PathBuf};
fn main() {
    println!("cargo:rerun-if-changed=plugin/Parameters.def");
    if env::var_os("CARGO_FEATURE_VST").is_none() {
        return;
    }
    let mut fields = String::new();
    for line in include_str!("plugin/Parameters.def").lines() {
        let (field, _) = line
            .strip_prefix("PK_PARAM(")
            .unwrap()
            .split_once(',')
            .unwrap();
        fields.push_str(&format!("{field}: f32,\n"));
    }
    fs::write(
        PathBuf::from(env::var_os("OUT_DIR").unwrap()).join("hit.rs"),
        format!("#[repr(C)]\n#[derive(Default)]\nstruct Hit {{\n{fields}}}\n"),
    )
    .unwrap();
}
