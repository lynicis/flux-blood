#!/usr/bin/env node
'use strict';

const { spawnSync } = require('node:child_process');
const { constants: { signals } } = require('node:os');
const { join } = require('node:path');

const target = `${process.platform}-${process.arch}`;
const executables = {
  'darwin-arm64': 'flux',
  'linux-arm64': 'flux',
  'linux-x64': 'flux',
  'win32-x64': 'flux.exe',
};

const executable = executables[target];
if (!executable) {
  console.error(`flux: unsupported platform ${target} (supported: macOS arm64, Linux arm64/x64 with glibc, Windows x64)`);
  process.exitCode = 1;
} else {
  const { error, status, signal } = spawnSync(
    join(__dirname, '..', 'vendor', target, executable),
    process.argv.slice(2),
    { stdio: 'inherit' },
  );
  if (error) {
    console.error(`flux: could not start the bundled executable for ${target}: ${error.message}`);
  }
  process.exitCode = signal ? 128 + signals[signal] : status ?? 1;
}
