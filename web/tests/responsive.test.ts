/**
 * @file Stylesheet & responsive layout verification (`web/tests/responsive.test.ts`)
 * confirming mobile (`320px`, `375px`), tablet (`768px`, `1024px`), desktop (`1280px`,
 * `1440px`), and ultrawide (`1920px`, `2560px`) media/container rules, `prefers-reduced-motion`,
 * `forced-colors`, and `pointer: coarse` (`>= 44px` touch targets).
 * @module tests/responsive.test
 */

import assert from 'node:assert/strict';
import * as fs from 'node:fs';
import * as path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';

const TEST_DIR = path.dirname(fileURLToPath(import.meta.url));
const STYLES_DIR = path.resolve(TEST_DIR, '..', 'styles');

test('Responsive CSS breakpoints cover 320px..2560px+, @container, reduced-motion, forced-colors, and coarse pointers', () => {
  const tokensCss = fs.readFileSync(path.join(STYLES_DIR, 'tokens.css'), 'utf8');
  const themesCss = fs.readFileSync(path.join(STYLES_DIR, 'themes.css'), 'utf8');
  const highlightCss = fs.readFileSync(path.join(STYLES_DIR, 'highlight.css'), 'utf8');
  const a11yCss = fs.readFileSync(path.join(STYLES_DIR, 'a11y.css'), 'utf8');
  const layoutCss = fs.readFileSync(path.join(STYLES_DIR, 'layout.css'), 'utf8');
  const componentsCss = fs.readFileSync(path.join(STYLES_DIR, 'components.css'), 'utf8');

  // 1. Relative fluid typography & zoom reflow tokens
  assert.match(tokensCss, /clamp\(/);
  assert.match(tokensCss, /--code-font-scale/);
  assert.match(layoutCss, /overflow-x:\s*clip/);

  // 2. Viewport breakpoint coverage:
  //    - Mobile 320px / 375px (`@media (max-width: 767px)`)
  //    - Tablet 768px / 1024px (`@media (min-width: 768px) and (max-width: 1279px)`)
  //    - Desktop 1280px / 1440px (`@media (min-width: 1280px) and (max-width: 1599px)`)
  //    - Ultrawide 1920px / 2560px (`@media (min-width: 1600px)`)
  assert.match(layoutCss, /@media\s*\(max-width:\s*767px\)/);
  assert.match(layoutCss, /@media\s*\(min-width:\s*768px\)\s*and\s*\(max-width:\s*1279px\)/);
  assert.match(layoutCss, /@media\s*\(min-width:\s*1280px\)\s*and\s*\(max-width:\s*1599px\)/);
  assert.match(layoutCss, /@media\s*\(min-width:\s*1600px\)/);

  // 3. CSS Container Queries on panes
  assert.match(layoutCss, /container-type:\s*inline-size/);
  assert.match(layoutCss, /@container\s+pane\s*\(max-width:\s*480px\)/);

  // 4. Horizontal scroll confined inside code listings & data tables
  assert.match(componentsCss, /\.code-listing[\s\S]*?overflow-x:\s*auto/);
  assert.match(componentsCss, /\.table-scroll[\s\S]*?overflow-x:\s*auto/);

  // 5. Coarse pointer >= 44px touch targets & reduced motion
  assert.match(a11yCss, /@media\s*\(pointer:\s*coarse\)[\s\S]*?min-width:\s*44px[\s\S]*?min-height:\s*44px/);
  assert.match(a11yCss, /@media\s*\(prefers-reduced-motion:\s*reduce\)/);

  // 6. Forced colors, prefers-color-scheme, prefers-contrast, and shared highlight selectors
  assert.match(themesCss, /@media\s*\(forced-colors:\s*active\)/);
  assert.match(themesCss, /@media\s*\(prefers-color-scheme:\s*light\)/);
  assert.match(themesCss, /@media\s*\(prefers-contrast:\s*more\)/);
  assert.match(highlightCss, /::highlight\(lt-opcode\)/);
  assert.match(highlightCss, /\.lt-tok--opcode/);
});
