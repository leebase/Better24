.PHONY: test-ts test-swift test-parity test-all build-web test-web test-server test-docker

test-ts:
	cd packages/engine && npm test

test-swift:
	cd apple/Better24Engine && swift test

test-parity:
	python3 -B tests/check_parity.py

test-all: test-ts test-swift test-parity

build-web:
	cd web && npm run build

test-web:
	cd web && npm test

test-server:
	cd server && npm test

test-docker:
	python3 -B tests/test_docker_security.py
