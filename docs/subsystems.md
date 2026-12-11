# Subsystems

- The shim answers the CUDA driver and runtime APIs, HSA and cuBLAS, so programs run unmodified.
- Lingua is the one IR in the middle. It never learns which vendor is on either side, and the build fails if anything tries to.
- Palare is a virtual device deep enough for ROCm's own runtime and the real amdgpu driver to run against it. See [PALARE.md](PALARE.md).
- Laene is for programs that want more than one device, with each device backed by whatever engine you configure.
- Pythia probes the vendor's own stack instead of trusting anyone's notes about it. Its Nvidia mega guzzler 3000 is the Extractor 3000, the Sifter 4000 and the NVIDIA Annihilator 5000. See [pythia/readme.md](../pythia/readme.md).
- why gives every refusal one of 318 numbered reasons and writes the abend dump.
