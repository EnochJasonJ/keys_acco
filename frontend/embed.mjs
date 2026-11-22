import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const [directory, output] = process.argv.slice(2);
const assets = [
  ['html', 'index.html'],
  ['script', 'keys.js'],
  ['css', 'keys.css'],
];
const content = assets.map(([name, file]) => {
  const bytes = readFileSync(join(directory, file));
  // Hex escapes form stable binary-safe C++ literals without huge initializer lists.
  const lines = [];
  for (let i = 0; i < bytes.length; i += 48) {
    const escaped = [...bytes.subarray(i, i + 48)]
      .map(value => '\\x' + value.toString(16).padStart(2, '0'))
      .join('');
    lines.push(`    "${escaped}"`);
  }
  return `inline constexpr char ${name}[] =\n${lines.join('\n')};\n`;
});
writeFileSync(output, '#pragma once\nnamespace keys::assets {\n' + content.join('\n') + '}\n');
