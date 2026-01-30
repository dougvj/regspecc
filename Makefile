



#
#project('Compile a register specification into usable code', 'c',
#        default_options : ['c_std=c99', 'werror=true', 'warning_level=3'])

#sources = files('src/main.c', 'src/reg_spec.c', 'src/parser.c', 'src/generator.c', 'src/validator.c')

#deps = [dependency('yaml-0.1')]

#executable('regspecc', sources, dependencies : deps)
# The folowing makefile is based on the previous meson.build file:
SRC_DIR = src
BUILD_DIR = build
CFLAGS = -std=c99 -Wall -Wextra -Werror -pedantic -g -Isrc
LDFLAGS = -lyaml

SRCS = $(wildcard $(SRC_DIR)/*.c)
OBJS = $(patsubst $(SRC_DIR)/%.c, $(BUILD_DIR)/%.o, $(SRCS))

$(BUILD_DIR)/regspecc: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(OBJS): | $(BUILD_DIR)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -c -o $@ $<


compile_commands.json: $(SRCS)
	bear -- make

.phony: clean

clean:
	rm -f $(BUILD_DIR)/*.o $(BUILD_DIR)/regspecc compile_commands.json
