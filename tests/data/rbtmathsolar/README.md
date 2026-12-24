# The sun's position's test data

What `tests/rbtmathsolar_tests.c`, `tests/rbtmathsolar_internal_tests.cpp` and
`tests/rbtmathsolar_bits_tests.c` include, made on 2026-12-23 by the tools
beside it. Each `.inc` is the stored reference: the library never writes one.

Below, `$D` is this folder, `$W` an empty working folder and `$R` the reference
program, `tests/rbtmathsolar_reference.c`: a second reading of the header's
Definition, over the public tan and atan2. Built by hand from the repository's
root, contraction off:

```
c++ -std=c++26 -O2 -ffp-contract=off -Iinclude -c src/math/rbtmathfunctions.cpp -o $W/functions.o
cc -std=c17 -O2 -ffp-contract=off -Iinclude -Itests -c tests/rbtmathsolar_reference.c -o $W/reference.o
c++ $W/reference.o $W/functions.o -lm -o $R
```

## noaa.inc

7,200 rows of NOAA's day spreadsheet, 30 places and dates (`noaa_scenarios.txt`)
of 240 rows each: its declination (column T), elevation (AE), refraction (AF)
and refracted elevation (AG). NOAA's work, a US Government work.

The spreadsheet isn't kept. It is
`https://gml.noaa.gov/grad/solcalc/NOAA_Solar_Calculations_day.ods`, SHA-256
`d013d001a7620645c3d1dd23b8d876f76d6fbae577df295330cb494a0c6cd3b5`: check it
before opening it. Run by LibreOffice 25.8.7.2, headless, its formulas
unchanged, with a profile of its own:

```
soffice -env:UserInstallation=file://$W/profile --headless --norestore --nodefault \
    "--accept=socket,host=127.0.0.1,port=28917;urp;" &
python3 -I $D/noaa_run.py $W/NOAA_Solar_Calculations_day.ods 28917 < $D/noaa_scenarios.txt > $W/noaa_rows.txt
python3 -I $D/to_inc.py noaa $W/noaa_rows.txt > $D/noaa.inc
```

The rows' SHA-256: `08eb54173ebb11d9c0f8466c589d483b664f1e511332744e47a71e6bfa5011f3`.

## horizons.inc

1,742 positions of the sun from JPL Horizons (DE441), airless, apparent and
topocentric, with its TDB - UT, and the bounds the test holds them to: the
reference program's worst a century and a pole, times 1.05, rounded up to 1e-4.
`queries.txt` has every query. Cited as JPL asks
(https://ssd.jpl.nasa.gov/about/, "Acknowledgements"):

> NASA/JPL Solar System Dynamics. Data retrieved on 2026 December 23. Horizons
> System. https://ssd.jpl.nasa.gov

```
cd $W && python3 -I $D/horizons.py ABC      # needs the network
$R horizons < $W/horizons_rows_ABC.txt > $W/angles.txt
python3 -I $D/to_inc.py horizons $W/horizons_rows_ABC.txt $W/angles.txt > $D/horizons.inc
```

The rows' SHA-256:
`1b611a19277e77f265be1b9a74d98f6484cc5df88f118b25622f92436d1fed70`. A rerun may
differ: Horizons' TDB - UT for dates to come follows its latest prediction. Two
of the 1,744 instants come back without a row (McMurdo 6719-06-25, Sydney
6401-04-15).

## golden.inc, hash.inc, edges.inc

From the reference program alone, over `tests/rbtmathsolar_inputs.h`'s
generator: 1,000 places and instants with their results' bits; the hash of
100,000 more; and the hour angle at the poles' instants, with a longitude where
it is exactly 0.

```
$R golden > $D/golden.inc
$R edges > $D/edges.inc
(echo "// rbtmathsolar_reference hash (README.md)."; $R hash) > $D/hash.inc
```

The same bytes from gcc 15.2.1 and clang 21.1.8 at -O0 and -O3.
