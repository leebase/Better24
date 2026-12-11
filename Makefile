.PHONY: test-ts test-swift test-parity test-all

test-ts:
	cd packages/engine && npm test

test-swift:
	cd apple/Better24Engine && swift test

test-parity:
	python3 -B tests/check_parity.py

test-all: test-ts test-swift test-parity
