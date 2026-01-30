project('Compile a register specification into usable code', 'c',
        default_options : ['c_std=c99', 'werror=true', 'warning_level=3'])

sources = files('src/main.c', 'src/reg_spec.c', 'src/parser.c', 'src/generator.c', 'src/validator.c')

deps = [dependency('yaml-0.1')]

executable('regspecc', sources, dependencies : deps)


