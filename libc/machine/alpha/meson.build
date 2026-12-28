
srcs_machine = [
	'setjmp.S', 'alpha_fp_emul.c', 'tls.c'
]

# Base CPU from cross-file (ev56 or ev67)
base_cpu = host_machine.cpu()
if base_cpu not in ['ev56', 'ev67']
    base_cpu = 'ev56'
endif

div_lib_dir = meson.current_source_dir() / 'lib'
alpha_ar = find_program('alpha-linux-gnu-ar')

foreach params : targets
    target = params['name']
    target_dir = params['dir']
    target_c_args = params['c_args']

    all_c_args = target_c_args + c_args

    target_cpu = base_cpu
    if '-mcpu=ev67' in all_c_args
        target_cpu = 'ev67'
    elif '-mcpu=ev56' in all_c_args
        target_cpu = 'ev56'
    endif

    is_soft_float = ('-msoft-float' in all_c_args) or ('-mno-fp-regs' in all_c_args)
    #target_mode = is_soft_float ? 'int' : 'fpu'
    target_mode = 'int'

    div_lib_file = div_lib_dir / 'libdivision_@0@_@1@.a'.format(target_cpu, target_mode)

    div_objs = custom_target(
        'alpha_div' + target,
        input: div_lib_file,
        output: [
            'division.o',
            'division_@0@_@1@.o'.format(target_cpu, target_mode)
        ],
        command: [
            'sh', '-c',
            'cd "$1" && "$2" x "$3"',
            '--', '@OUTDIR@', alpha_ar.full_path(), '@INPUT@'
        ]
    )

    set_variable('lib_machine' + target,
                 static_library('machine' + target,
                                [srcs_machine, div_objs],
                                pic: use_pic,
                                include_directories: inc,
                                c_args: target_c_args + c_args + arg_fnobuiltin + arg_fnolto))
endforeach