# Legacy Python translators (test oracle, not used by anything)

The milestone-1 translators: `cursedc/hc2c.py` (HolyC to C) and `cursedc/c2hc.py` (C subset to HolyC, needs `pycparser`).
They were replaced by the C programs `holyc2c` and `c2holyc` (`src/`). They stay here, unchanged except for paths, because they
are the reference the C versions were compared against byte for byte:

    tools/legacy-python/tests/parity_hc2c.sh      # holyc2c vs hc2c.py over the corpus, the Temple trees and mutants (OS=<SunshineOS checkout>)
    python3 tools/legacy-python/tests/parity_c2hc.py build/c2holyc FILES...     # c2holyc vs c2hc.py (comments stripped for pycparser)
    python3 tools/legacy-python/tests/mutate_c2hc.py build/c2holyc N SEED       # N token-level mutants of the C corpus
    cd tools/legacy-python && python3 -m unittest discover -s tests            # the old unit tests

Nothing in the build, `make check` or the install depends on this directory. It may be deleted once the parity numbers in
`docs/translators.md` are no longer wanted.
