.PHONY: test-ts test-swift test-parity test-all build-web test-web test-server test-docker \
	test-c-engine test-linux-png test-linux-ui linux test-linux linux-native

CC ?= cc
ZIG ?= zig
PYTHON ?= python3 -B
CFLAGS_C11 := -std=c11 -O2 -Wall -Wextra -Werror
CFLAGS_ASAN := -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer

ENGINE_SRCS := linux/src/b24_engine.c
PNG_SRCS := linux/src/b24_png.c
APP_SRCS := linux/src/b24_engine.c linux/src/b24_png.c linux/src/b24_sdl2_loader.c \
	linux/src/b24_game_session.c linux/src/b24_storage.c linux/src/b24_retro_ui.c linux/src/b24_linux_main.c

test-ts:
	cd packages/engine && npm test

test-swift:
	cd apple/Better24Engine && swift test

build/b24_parity_cli: linux/src/b24_engine.h $(ENGINE_SRCS) linux/src/b24_parity_cli.c
	@mkdir -p build
	$(CC) $(CFLAGS_C11) $(ENGINE_SRCS) linux/src/b24_parity_cli.c -o $@

test-parity: build/b24_parity_cli
	$(PYTHON) tests/check_parity.py

test-all: test-ts test-swift test-parity

build-web:
	cd web && npm run build

test-web:
	cd web && npm test

test-server:
	cd server && npm test

test-docker:
	$(PYTHON) tests/test_docker_security.py

test-c-engine: build/b24_parity_cli
	@mkdir -p build
	$(CC) $(CFLAGS_ASAN) $(ENGINE_SRCS) linux/src/b24_parity_cli.c -o build/b24_parity_cli_asan
	$(ZIG) cc -target x86_64-linux-gnu.2.31 $(CFLAGS_C11) $(ENGINE_SRCS) linux/src/b24_parity_cli.c -o build/b24_parity_cli_zig
	@rm -f build/b24_parity_cli_zig
	./build/b24_parity_cli --self-test
	./build/b24_parity_cli_asan --self-test
	@MallocStackLogging=1 leaks --atExit -- ./build/b24_parity_cli --self-test > build/_leaks_self.txt && tail -n 3 build/_leaks_self.txt && grep -q "0 leaks for 0 total leaked bytes" build/_leaks_self.txt
	@$(PYTHON) -c "import json, tests.check_parity as cp; cmds,_=cp.build_manifest(); open('build/_parity.ndjson','w').write(''.join(json.dumps(c,ensure_ascii=False)+'\n' for c in cmds))"
	./build/b24_parity_cli_asan build/_parity.ndjson > /dev/null
	@MallocStackLogging=1 leaks --atExit -- ./build/b24_parity_cli build/_parity.ndjson > build/_leaks_parity.txt && tail -n 3 build/_leaks_parity.txt && grep -q "0 leaks for 0 total leaked bytes" build/_leaks_parity.txt
	@$(PYTHON) -c "import json, subprocess; r1=subprocess.run(['./build/b24_parity_cli_asan'], input=(b'['*100000 + b'\n'), capture_output=True, check=True); assert r1.stdout.decode().strip()=='{\"ok\":false,\"error\":\"INVALID_ARGUMENT\"}'; r2=subprocess.run(['./build/b24_parity_cli_asan'], input=(json.dumps({'cmd':'canonical_ast','expr':'+'.join(['1']*60000)})+'\n').encode(), capture_output=True, check=True); assert r2.stdout.decode().strip()=='{\"ok\":false,\"error\":\"INPUT_TOO_LONG\"}'; print('ASan depth/length DoS bounds PASS')"
	@rm -f build/_parity.ndjson build/_leaks_self.txt build/_leaks_parity.txt

test-linux-png:
	@mkdir -p build
	$(PYTHON) scripts/build_linux_decks.py --out build/linux-assets > /dev/null
	$(CC) $(CFLAGS_C11) -Ilinux/src $(PNG_SRCS) tests/test_linux_png.c -o build/test_linux_png
	$(CC) $(CFLAGS_ASAN) -Ilinux/src $(PNG_SRCS) tests/test_linux_png.c -o build/test_linux_png_asan
	./build/test_linux_png build/linux-assets/decks/linen-classic/face.png
	./build/test_linux_png_asan build/linux-assets/decks/midnight-deco/back.png
	@$(PYTHON) -c "import subprocess, tempfile; from pathlib import Path; import scripts.build_linux_decks as b; assets = Path('build/linux-assets'); targets = list((assets / 'decks').glob('*/*.png')) + [assets / 'Better24.png']; td = tempfile.TemporaryDirectory(); [ (lambda p: (lambda w,h,rgba: (Path(td.name, 'ref.rgba').write_bytes(rgba), subprocess.run(['./build/test_linux_png_asan', '--verify-raw', str(p), str(Path(td.name, 'ref.rgba')), str(w), str(h)], check=True)))(*b.decode_png_to_rgba8(p.read_bytes())))(t) for t in targets ]; ep = Path(td.name, 'c_enc.png'); subprocess.run(['./build/test_linux_png_asan', '--encode-raw', str(ep)], check=True); cw,ch,cr = b.decode_png_to_rgba8(ep.read_bytes()); assert (cw,ch)==(4,3) and cr==bytes((i*37+11)&0xFF for i in range(48)); td.cleanup(); print('Bidirectional PNG pixel verification PASS (9 assets + C encoder)')"

test-linux-ui:
	@mkdir -p build build/smoke-linux
	$(PYTHON) scripts/build_linux_decks.py --out build/linux-assets > /dev/null
	$(CC) $(CFLAGS_C11) -DB24_SDL2_DYNAMIC=1 -Ilinux/src $$(sdl2-config --cflags) linux/src/b24_sdl2_loader.c tests/test_sdl2_abi.c -o build/test_sdl2_abi
	./build/test_sdl2_abi
	$(CC) $(CFLAGS_C11) -Ilinux/src $(ENGINE_SRCS) linux/src/b24_game_session.c tests/test_linux_session.c -o build/test_linux_session
	$(CC) $(CFLAGS_ASAN) -Ilinux/src $(ENGINE_SRCS) linux/src/b24_game_session.c tests/test_linux_session.c -o build/test_linux_session_asan
	./build/test_linux_session
	./build/test_linux_session_asan
	$(CC) $(CFLAGS_C11) -Ilinux/src $(ENGINE_SRCS) linux/src/b24_storage.c tests/test_linux_storage.c -o build/test_linux_storage
	$(CC) $(CFLAGS_ASAN) -Ilinux/src $(ENGINE_SRCS) linux/src/b24_storage.c tests/test_linux_storage.c -o build/test_linux_storage_asan
	./build/test_linux_storage
	./build/test_linux_storage_asan
	$(CC) $(CFLAGS_C11) -DB24_SDL2_DYNAMIC=1 -Ilinux/src $(APP_SRCS) -lm -o build/Better24_host
	$(CC) $(CFLAGS_ASAN) -DB24_SDL2_DYNAMIC=1 -Ilinux/src $(APP_SRCS) -lm -o build/Better24_host_asan
	@XDG_TMP=$$(mktemp -d /tmp/b24_xdg_smoke.XXXXXX) && \
		env -u DISPLAY -u WAYLAND_DISPLAY SDL_VIDEODRIVER=x11 XDG_CONFIG_HOME="$$XDG_TMP" ./build/Better24_host --smoke-test build/smoke-linux && \
		test -z "$$(ls -A "$$XDG_TMP")" && \
		env -u DISPLAY -u WAYLAND_DISPLAY SDL_VIDEODRIVER=x11 XDG_CONFIG_HOME="$$XDG_TMP" ./build/Better24_host_asan --smoke-test build/smoke-linux && \
		test -z "$$(ls -A "$$XDG_TMP")" && \
		rm -rf "$$XDG_TMP"

linux:
	@rm -rf build/linux-dist build/Better24-linux-x86_64.tar.gz
	@mkdir -p build/linux-dist/Better24
	$(ZIG) cc -target x86_64-linux-gnu.2.31 $(CFLAGS_C11) -DB24_SDL2_DYNAMIC=1 -Ilinux/src $(APP_SRCS) -lm -ldl -lpthread -Wl,--strip-all -o build/linux-dist/Better24/Better24
	$(PYTHON) scripts/build_linux_decks.py --out build/linux-dist/Better24 > /dev/null
	cp linux/Better24.desktop build/linux-dist/Better24/Better24.desktop
	cp linux/README-LCOS.txt build/linux-dist/Better24/README-LCOS.txt
	cp LICENSE build/linux-dist/Better24/LICENSE
	$(PYTHON) scripts/build_linux_decks.py --tar-dist build/linux-dist --tar-out build/Better24-linux-x86_64.tar.gz

test-linux: linux
	$(PYTHON) tests/check_linux_elf.py --dist build/linux-dist --tarball build/Better24-linux-x86_64.tar.gz > build/_elf_audit_1.json
	@$(PYTHON) -c "import json; d=json.load(open('build/_elf_audit_1.json')); print('Build 1 SHA-256:', d['tarball']['tarballSha256'])"
	@SHA1=$$($(PYTHON) -c "import json; print(json.load(open('build/_elf_audit_1.json'))['tarball']['tarballSha256'])") && \
		$(MAKE) linux && \
		$(PYTHON) tests/check_linux_elf.py --dist build/linux-dist --tarball build/Better24-linux-x86_64.tar.gz --expected-sha "$$SHA1"
	@rm -f build/_elf_audit_1.json

linux-native:
	@mkdir -p build build/smoke-linux-native
	$(PYTHON) scripts/build_linux_decks.py --out build/linux-assets > /dev/null
	$(CC) $(CFLAGS_C11) -DB24_SDL2_DYNAMIC=0 -Ilinux/src $$(sdl2-config --cflags) $(APP_SRCS) $$(sdl2-config --libs) -lm -o build/Better24-native
	@XDG_TMP=$$(mktemp -d /tmp/b24_xdg_native.XXXXXX) && \
		env -u DISPLAY -u WAYLAND_DISPLAY SDL_VIDEODRIVER=x11 XDG_CONFIG_HOME="$$XDG_TMP" ./build/Better24-native --smoke-test build/smoke-linux-native && \
		test -z "$$(ls -A "$$XDG_TMP")" && \
		rm -rf "$$XDG_TMP"
