(function (root) {
  "use strict";

  const BATTERY_OF = { danger: "low", success: "charging" };

  root.RipplWords = {
    showColor(view, name) {
      if (BATTERY_OF[name]) {
        Object.assign(view, { screen: "list", battery: BATTERY_OF[name] });
      }
    },
    colorGroups: [
      { title: "Page", names: ["background", "text", "text_secondary", "text_tertiary", "divider"] },
      {
        title: "Selected row",
        short: "Row",
        names: ["selection_top", "selection_background", "selection_shine", "selection_text"],
      },
      { title: "Header", short: "Header", names: ["header_top", "header_background", "header_text"] },
      { title: "Marks", names: ["chevron", "scrollbar_thumb", "danger", "success"] },
    ],
    colors: {
      background: ["Background", "Lists and plain screens"],
      text: ["Text", "Labels and titles"],
      text_secondary: ["Second text", "Values and artists"],
      text_tertiary: ["Faint text", "The faintest text and marks"],
      divider: ["Divider", "Thin lines and the progress track"],
      selection_top: ["Top", "Where the row's shade starts"],
      selection_background: ["Bottom", "Where the row's shade ends"],
      selection_shine: ["Shine", "The line along the top"],
      selection_text: ["Text", "On the selected row"],
      header_top: ["Top", "Where the header's shade starts"],
      header_background: ["Bottom", "Where the header's shade ends"],
      header_text: ["Text", "The title"],
      chevron: ["Arrow", "On rows that open something"],
      scrollbar_thumb: ["Scrollbar", "Its moving part"],
      danger: ["Low battery", "And other warnings"],
      success: ["Charging", "The battery while it charges"],
    },
    boxes: {
      selection: ["Selected row, shaded", "list"],
      selection_flat: ["Selected row, flat", "list"],
      selection_outline: ["Selected row, outline", "list"],
      header: ["Header", "list"],
      toast: ["Toast", "toast"],
      section: ["Fast-scroll letter", "letters"],
      scrollbar_thumb: ["Scrollbar", "list"],
      progress_track: ["Progress: empty", "playing"],
      progress_fill: ["Progress: played", "playing"],
      progress_active: ["Progress: while seeking", "playing"],
    },
    spacing: {
      row_height: "Row height",
      padding: "Side margins",
      row_padding: "Margins inside rows",
      scrollbar_width: "Scrollbar width",
      scrollbar_inset: "Scrollbar from the edge",
      detail_gap: "Between label and value",
    },
    layout: {
      cover: "Cover",
      title: "Song",
      artist: "Artist",
      album: "Album",
      format: "Format",
      detail: "Bit rate and place",
      modes: "Shuffle and repeat",
      progress: "Progress bar",
      times: "Times",
      lyrics: "Lyrics",
    },
  };
})(globalThis);
