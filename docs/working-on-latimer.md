# Working on Latimer itself

The translator itself is a bit of a doozy but not too large all things considered. It's around 37,340 semicolons of C in `src/`, with about as much again in `tests/`, and [agents.md](agents.md) has a key to every file.

If you feel like editing Latimer in any way the below is quite useful:

    make test       every test, each in its own process
    make assay      every encoding table against its assembler
    make layers     who may name whom
    make rules      the rules, as far as a script can check
    make cites      every hardware fact says where it was read
    make sources    every document the specs cite is where they say
    make gen        regenerate tables/ from spec/, needs OCaml
    make regen      every generated spec file is what its generator makes
    make help       everything else
