import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { cp, mkdtemp, readFile, readdir, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

const source = fileURLToPath(new URL(".", import.meta.url));
const oldRelease = {
  schemaVersion: 1,
  product: "Age of Battles",
  channel: "alpha",
  available: true,
  version: "2026.12.14.1",
  publishedAt: "2026-12-14",
  source: { commit_sha: "a".repeat(40) },
  platforms: {
    "windows-x64": {
      fileName: "AgeOfBattles-Windows-x64-Setup-2026.12.14.1.exe",
      size: 582900009,
      sha256: "b".repeat(64),
      url: "https://wargamesrealms.ru/ageofbattles/AgeOfBattles-Windows-x64-Setup-2026.12.14.1.exe"
    }
  }
};
const borRelease = {
  ...oldRelease,
  product: "Banners of Realms",
  version: "2026.12.24.1",
  publishedAt: "2026-12-24",
  platforms: {
    "windows-x64": {
      fileName: "BOR-Windows-x64-Setup-2026.12.24.1.exe",
      size: 640000000,
      sha256: "c".repeat(64),
      url: "https://wargamesrealms.ru/ageofbattles/BOR-Windows-x64-Setup-2026.12.24.1.exe"
    }
  }
};

async function setup(t, release) {
  const project = await mkdtemp(join(tmpdir(), "bor-landing-test-"));
  t.after(() => rm(project, { recursive: true, force: true }));
  await Promise.all([
    cp(join(source, "public"), join(project, "public"), { recursive: true }),
    cp(join(source, "build.mjs"), join(project, "build.mjs")),
    writeFile(join(project, "release.json"), JSON.stringify(release))
  ]);
  return project;
}

async function build(project, archivePath = "") {
  execFileSync(process.execPath, ["build.mjs"], {
    cwd: project,
    env: { ...process.env, BOR_LOCAL_ZIP: archivePath, AOB_RELEASE_COMMIT: "" }
  });
  return readFile(join(project, "dist", "index.html"), "utf8");
}

test("the public BOR installer gets current alpha branding and bilingual setup instructions", async (t) => {
  const project = await setup(t, borRelease);
  const page = await build(project);
  const latest = await readFile(join(project, "dist", "channels", "alpha", "latest.json"), "utf8");

  assert.match(page, /Альфа-версия · Banners of Realms · 2026\.12\.24\.1/);
  assert.match(page, /Alpha version · Banners of Realms · 2026\.12\.24\.1/);
  assert.match(page, /href="https:\/\/wargamesrealms\.ru\/ageofbattles\/BOR-Windows-x64-Setup-2026\.12\.24\.1\.exe"/);
  assert.match(page, /Run the downloaded Banners of Realms installer and choose a setup language/);
  assert.match(page, /data-en="[^"]*Russian by default[^"]*-culture=en[^"]*only the menus[^<]*>[^<]*по умолчанию[^<]*-culture=en[^<]*только меню/i);
  assert.doesNotMatch(page, /Age of Battles|former game title|прежнее название|Previous alpha|Предыдущая альфа|English\.cmd/);
  assert.deepEqual(JSON.parse(latest), borRelease);
});

test("the public build serves its assets relative to the landing page", async (t) => {
  const project = await setup(t, borRelease);
  const page = await build(project);
  const entries = await readdir(join(project, "dist"));
  const assets = [...page.matchAll(/(?:src|href|srcset)="([^"]+)"/g)]
    .flatMap(([, value]) => value.split(",").map((candidate) => candidate.trim().split(/\s/)[0]))
    .filter((asset) => /\.(css|js|webp)(\?|$)/.test(asset));

  assert.ok(assets.some((asset) => asset.startsWith("site.css")));
  assert.ok(assets.includes("language.js"));
  assert.ok(assets.includes("battlefront.webp"));
  for (const asset of assets) {
    const url = new URL(asset, "https://wargamesrealms.ru/ageofbattles/");
    assert.equal(url.origin, "https://wargamesrealms.ru");
    assert.equal(url.pathname, "/ageofbattles/" + asset.split("?")[0]);
    assert.ok(entries.includes(asset.split("?")[0]), `${asset} is missing from dist`);
  }
});

test("the former installer retains its original download and instructions", async (t) => {
  const project = await setup(t, oldRelease);
  const page = await build(project);

  assert.match(page, /Предыдущая альфа · Age of Battles/);
  assert.match(page, /Previous alpha · Age of Battles/);
  assert.match(page, /href="https:\/\/wargamesrealms\.ru\/ageofbattles\/AgeOfBattles-Windows-x64-Setup-2026\.12\.14\.1\.exe"/);
  assert.match(page, /former game title/);
  assert.doesNotMatch(page, /-culture=en|English\.cmd/);
});

test("ZIP preview is local and its archive is removed by a subsequent public build", async (t) => {
  const project = await setup(t, borRelease);
  const fileName = "BOR-Windows-x64-abcdef0.zip";
  const archivePath = join(project, fileName);
  await writeFile(archivePath, "ZIP fixture");
  const page = await build(project, archivePath);

  assert.ok(page.includes(`href="${fileName}"`));
  assert.match(page, /English\.cmd/);
  assert.doesNotMatch(page, /-culture=en|former game title|BOR-Windows-x64-Setup/);
  assert.equal(await readFile(join(project, "dist", fileName), "utf8"), "ZIP fixture");

  await build(project);
  assert.ok(!(await readdir(join(project, "dist"))).includes(fileName));
});
