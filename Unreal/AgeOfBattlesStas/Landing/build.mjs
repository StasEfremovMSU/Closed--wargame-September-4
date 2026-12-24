import { createHash } from "node:crypto";
import { createReadStream } from "node:fs";
import { copyFile, mkdir, readFile, readdir, stat, unlink, writeFile } from "node:fs/promises";
import { basename, isAbsolute, resolve } from "node:path";

const release = JSON.parse(await readFile("release.json", "utf8"));
const windows = release.platforms["windows-x64"];
const download = new URL(windows.url);
if (download.origin !== "https://wargamesrealms.ru" ||
    !/^[A-Za-z0-9._-]+\.exe$/.test(windows.fileName) ||
    download.pathname !== "/ageofbattles/" + windows.fileName ||
    !Number.isSafeInteger(windows.size) || windows.size <= 0 ||
    !/^[0-9a-f]{64}$/.test(windows.sha256) ||
    !/^\d{4}\.\d{2}\.\d{2}\.\d+$/.test(release.version) ||
    !/^\d{4}-\d{2}-\d{2}$/.test(release.publishedAt) || release.channel !== "alpha") {
  throw new Error("Invalid Windows release manifest");
}

const commit = process.env.AOB_RELEASE_COMMIT;
if (commit) {
  if (!/^[0-9a-f]{40}$/.test(commit)) throw new Error("Invalid release commit");
  release.source = { commit_sha: commit };
}

const archivePath = process.env.BOR_LOCAL_ZIP;
const archiveNamePattern = /^BOR-Windows-x64-([0-9a-f]{7,40})\.zip$/;
const borProduct = "Banners of Realms";
const isBorRelease = release.product === borProduct;
const isCurrentAlpha = Boolean(archivePath) || isBorRelease;
const downloadInfo = {
  url: windows.url,
  size: windows.size,
  sha256: windows.sha256,
  product: release.product,
  version: release.version,
  date: release.publishedAt,
  buttonRu: "Скачать для Windows",
  buttonEn: "Download for Windows",
  labelRu: isCurrentAlpha ? "Альфа-версия" : "Предыдущая альфа",
  labelEn: isCurrentAlpha ? "Alpha version" : "Previous alpha"
};

let archiveName;
if (archivePath) {
  archiveName = basename(archivePath);
  const match = archiveNamePattern.exec(archiveName);
  if (!isAbsolute(archivePath) || !match) {
    throw new Error("BOR_LOCAL_ZIP must be an absolute path to BOR-Windows-x64-<sha>.zip");
  }
  const archive = await stat(archivePath);
  if (!archive.isFile() || archive.size === 0) {
    throw new Error("BOR_LOCAL_ZIP must point to a nonempty file");
  }
  const hash = createHash("sha256");
  for await (const chunk of createReadStream(archivePath)) {
    hash.update(chunk);
  }
  Object.assign(downloadInfo, {
    url: archiveName,
    size: archive.size,
    sha256: hash.digest("hex"),
    product: borProduct,
    version: match[1],
    date: "2026-12-24",
    buttonRu: "Скачать ZIP для Windows",
    buttonEn: "Download ZIP for Windows"
  });
}

const instructionSections = archivePath ? ["archive"] : ["installer"];
if (!archivePath && isBorRelease) instructionSections.push("bor-installer");
const template = (await readFile("public/index.html", "utf8")).replace(
  /^ *<!-- (installer|bor-installer|archive)-only -->\r?\n([\s\S]*?)^ *<!-- end-download-instructions -->\r?\n/gm,
  (_, kind, content) => instructionSections.includes(kind) ? content : ""
);
const date = new Date(downloadInfo.date);
const dateFormat = { day: "numeric", month: "long", year: "numeric", timeZone: "UTC" };
const fields = {
  DOWNLOAD_PATH: downloadInfo.url,
  DOWNLOAD_BUTTON_RU: downloadInfo.buttonRu,
  DOWNLOAD_BUTTON_EN: downloadInfo.buttonEn,
  INSTALL_INTRO_RU: isBorRelease
    ? "Запустите скачанный установщик Banners of Realms и выберите язык установки."
    : "Запустите скачанный установщик. В нём пока отображается прежнее название игры.",
  INSTALL_INTRO_EN: isBorRelease
    ? "Run the downloaded Banners of Realms installer and choose a setup language."
    : "Run the downloaded installer. It displays the former game title, Age of Battles.",
  RELEASE_LABEL_RU: downloadInfo.labelRu,
  RELEASE_LABEL_EN: downloadInfo.labelEn,
  RELEASE_PRODUCT: downloadInfo.product.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/"/g, "&quot;"),
  SIZE_MB: Math.round(downloadInfo.size / 1_000_000),
  RELEASE_VERSION: downloadInfo.version,
  RELEASE_DATE: downloadInfo.date,
  DATE_LABEL: new Intl.DateTimeFormat("ru-RU", dateFormat).format(date).replace(/\sг\.$/u, ""),
  DATE_LABEL_EN: new Intl.DateTimeFormat("en-GB", dateFormat).format(date),
  SHA256: downloadInfo.sha256
};
const page = template.replace(/\{\{([A-Z_0-9]+)\}\}/g, (_, name) => {
  if (!(name in fields)) throw new Error("Unknown release field: " + name);
  return fields[name];
});
await mkdir("dist/channels/alpha", { recursive: true });
if (archivePath) {
  const destination = resolve("dist", archiveName);
  if (resolve(archivePath) !== destination) await copyFile(archivePath, destination);
} else {
  // A standard build can reuse a directory previously built for local preview.
  for (const entry of await readdir("dist", { withFileTypes: true })) {
    if (entry.isFile() && archiveNamePattern.test(entry.name)) {
      await unlink(resolve("dist", entry.name));
    }
  }
}
await Promise.all([
  writeFile("dist/index.html", page),
  copyFile("public/site.css", "dist/site.css"),
  copyFile("public/language.js", "dist/language.js"),
  copyFile("public/battlefront.webp", "dist/battlefront.webp"),
  copyFile("public/waterloo-hougoumont-1280.webp", "dist/waterloo-hougoumont-1280.webp"),
  copyFile("public/waterloo-hougoumont.webp", "dist/waterloo-hougoumont.webp"),
  copyFile("public/sekigahara-1280.webp", "dist/sekigahara-1280.webp"),
  copyFile("public/sekigahara.webp", "dist/sekigahara.webp"),
  copyFile("public/stonewatch-1280.webp", "dist/stonewatch-1280.webp"),
  copyFile("public/stonewatch.webp", "dist/stonewatch.webp"),
  writeFile("dist/channels/alpha/latest.json", JSON.stringify(release, null, 2) + "\n")
]);
