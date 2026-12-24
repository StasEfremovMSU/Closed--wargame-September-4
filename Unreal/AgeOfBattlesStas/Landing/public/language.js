const languageSwitch = document.querySelector(".language-switch");
const languageButtons = languageSwitch.querySelectorAll("button");
const storageKey = "bor-landing-language";
const translations = [];

for (const [marker, attribute] of [
  ["data-en", null],
  ["data-en-alt", "alt"],
  ["data-en-aria-label", "aria-label"],
  ["data-en-content", "content"]
]) {
  for (const element of document.querySelectorAll(`[${marker}]`)) {
    translations.push({
      element,
      attribute,
      ru: attribute ? element.getAttribute(attribute) : element.textContent,
      en: element.getAttribute(marker)
    });
  }
}

function showLanguage(language) {
  document.documentElement.lang = language;

  for (const translation of translations) {
    const { element, attribute } = translation;
    if (attribute) {
      element.setAttribute(attribute, translation[language]);
    } else {
      element.textContent = translation[language];
    }
  }

  for (const element of document.querySelectorAll("[data-ru-only]")) {
    element.hidden = language !== "ru";
  }

  for (const button of languageButtons) {
    button.setAttribute("aria-pressed", String(button.dataset.language === language));
  }
}

let language = "ru";
try {
  if (localStorage.getItem(storageKey) === "en") language = "en";
} catch {
  // Some browser settings block storage on local files.
}
showLanguage(language);
languageSwitch.hidden = false;

for (const button of languageButtons) {
  button.addEventListener("click", () => {
    const selected = button.dataset.language;
    showLanguage(selected);
    try {
      localStorage.setItem(storageKey, selected);
    } catch {
      // The switch still works for the open page.
    }
  });
}
