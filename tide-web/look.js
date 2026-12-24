(function (root) {
  "use strict";

  const LATTE = {
    background: "#dce0e8",
    surface: "#eff1f5",
    "surface-variant": "#ccd0da",
    "surface-light": "#e6e9ef",
    "on-background": "#4c4f69",
    "on-surface": "#4c4f69",
    "on-surface-variant": "#5c5f77",
    primary: "#8839ef",
    "on-primary": "#eff1f5",
    secondary: "#ccd0da",
    "on-secondary": "#4c4f69",
    outline: "#8c8fa1",
    error: "#d20f39",
    warning: "#df8e1d",
    success: "#40a02b",
    guide: "#e64553",
    selected: "#1e66f5",
  };

  const MOCHA = {
    background: "#11111b",
    surface: "#1e1e2e",
    "surface-variant": "#45475a",
    "surface-light": "#313244",
    "on-background": "#cdd6f4",
    "on-surface": "#cdd6f4",
    "on-surface-variant": "#a6adc8",
    primary: "#cba6f7",
    "on-primary": "#11111b",
    secondary: "#45475a",
    "on-secondary": "#cdd6f4",
    outline: "#7f849c",
    error: "#f38ba8",
    warning: "#f9e2af",
    success: "#a6e3a1",
    guide: "#eba0ac",
    selected: "#89b4fa",
  };

  const ICONS = {
    dropdown: "arrow_drop_down",
    complete: "check",
    clear: "close",
    close: "close",
    checkboxOn: "check_box",
    checkboxOff: "check_box_outline_blank",
    checkboxIndeterminate: "indeterminate_check_box",
    expand: "expand_more",
    collapse: "expand_less",
    next: "chevron_right",
    prev: "chevron_left",
    menu: "menu",
    plus: "add",
    minus: "remove",
    upload: "upload",
  };

  const field = { variant: "outlined", density: "compact", hideDetails: "auto", color: "primary" };

  function createLook() {
    return Vuetify.createVuetify({
      theme: {
        defaultTheme: "system",
        themes: {
          light: { dark: false, colors: LATTE },
          dark: { dark: true, colors: MOCHA },
        },
      },
      icons: {
        defaultSet: "symbols",
        aliases: ICONS,
        sets: {
          symbols: { component: ({ tag, icon }) => Vue.h(tag, { class: "symbol", "aria-hidden": "true" }, [icon]) },
        },
      },
      defaults: {
        VBtn: { rounded: "pill", variant: "flat" },
        VCard: { rounded: "xl", elevation: 0 },
        VCombobox: field,
        VList: { bgColor: "transparent" },
        VMenu: { VList: { bgColor: "surface-light", rounded: "lg", density: "compact" } },
        VNumberInput: { ...field, controlVariant: "stacked", inset: true },
        VSelect: field,
        VSlider: { hideDetails: true, color: "primary" },
        VSwitch: { hideDetails: true, inset: true, color: "primary", density: "compact" },
        VTextField: field,
        VTextarea: field,
        VTooltip: { openDelay: 400 },
      },
    });
  }

  root.RipplLook = { createLook };
})(globalThis);
