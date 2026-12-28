---
name: review-design
description: Reviews the screens, texts and controls of the menu. Use for every new or changed feature that somebody can see, before it is merged.
---

**A new feature with a UI is merged only after this review.** The author hands in a picture of every screen and state: normal,
empty, longest text, waiting, error, question. In Classic, Classic with the theme CRT Green, and every other look, and the main
screen once without an Expansion Pak. `emulator-test` makes them. A state without a picture counts as not checked.

Look at each picture first as somebody on a couch, 3 meters from a tube TV, who doesn't know the menu. What is this, what is selected,
what do I press? Then go through the list. For each finding give the screen, what is wrong and the fix, with coordinates, colors or
words. Say which ones block the merge. What is only taste never does. Add one or two ideas that would make it special, with their cost.

- **Buttons.** The bottom shows every button that does something here, and none that doesn't. `A` does what is selected, `B` goes back
  one step, `Start` opens the menu or does the big thing of the page, `R` options, `L` random or the manual, `Z` the other view,
  C left and right the tabs. While typing, `B` deletes and `Start` is done. "A: Play" only stands where a game starts.
- **Controls line.** Classic has two rows, about 60 characters each with the clock out of the way. A look has one row on lists, Discover and the page of a game, and two on other pages, and leaves out what doesn't fit, so the important ones come first.
- **The usual case takes one press.** What people mostly want is selected already. A new feature adds no question, page or row for somebody who doesn't use it.
- **One selection.** Exactly one thing is selected, and it shows without color alone. A gray bar behind a large tile doesn't show
  in CRT Green, so tiles and covers get a frame. A list or menu keeps its other rows where they were when one is added.
- **Focus stays.** After back, an error, a question, a picture that loads or a change of the view, the same thing is selected.
- **Safe area.** Text and everything that matters is inside x 32 to 608 and y 24 to 456. Only background goes further.
- **Size.** Text is never smaller than the font of the menu (15) or of the look. Lines are 18 to 19 pixels apart, 24 in the lists of a look. Horizontal lines
  and gaps are at least 2 pixels, because 1 pixel flickers on an interlaced picture. What matters most on a page is larger than text, or stands alone.
- **Contrast.** Normal text has at least 4.5:1 to what is behind it, and gray or colored text 3:1, in all 13 themes and in the looks, also on the selected row, on a
  background picture and on art. `STL_ORANGE` and `STL_RED` on a selected row miss that in Solarized and Nord, so don't use them there. Colors come from the palette and
  the styles (`STL_*`, `look_page_style`). Whatever a color says is also said by a word, a letter or a shape.
  In Poster the ground can have any color: pick styles with `ink_on` in `poster_color.h`, and add new pairs to `tests/host/test_poster_color.c`.
- **Line length.** Running text has at most 60 characters in a line, a message at most 40 and about six lines. The longest name is cut with "…"
  or wraps, and never runs into something else. Try "The Legend of Zelda: Ocarina of Time" and a player with 12 letters.
- **Words.** Short, plain, American English. The first line says what happened or what this is. The same thing has the same name everywhere:
  Controller Pak, virtual pak, older saves, look, theme, SD card. No "error", "failed", "invalid", no codes, no file names unless somebody needs them on a PC.
  Buttons are verbs. "Delete" destroys something, "Remove" only takes it off a list. "..." only for what goes on with a question. A dry joke is fine where nothing went wrong.
- **Empty.** An empty screen says why it is empty and which button helps.
- **Errors.** What happened, what is still safe, what to do now. "The save can't be written. The SD card may be full or write-protected."
  An error stays until a button is pressed and goes back to where one was.
- **Questions.** Ask before anything that can't be undone, and only then. The question names the thing, says what is lost and what stays, and has
  "A: Delete        B: Cancel" in its last line. What can be undone happens at once.
- **Waiting.** A press shows something in the next frame. Over 0.2 seconds it says what it does, over 2 seconds it shows how far it is. Never a black or frozen picture. What arrives late has its place kept free.
- **All looks.** Built from the shared components, it is right in Classic and at home in the others. A light page (Friday Night) needs dark text and dark edges.
  Dialogs use `ui_components_messagebox_draw`, so that a look can draw the keys.
- **4 MB.** Without an Expansion Pak it works or its row isn't there. Pictures give way before text.
- **Calm.** Nothing blinks, jumps or flickers. Movement starts with a press and is over in 0.3 seconds. The screen is still when nobody touches it, except for the music, a video or the look's own light. 60 fps, see `review-performance`.
- **No flashing.** No quarter of the screen changes between clearly light and dark, or to strong red and back, more than three times in a second. That can cause seizures.
  Check everything that moves by itself or with the music with `tools/emulator/check_flashing.py`, see `emulator-test`. A flash blocks the merge.
- **Sounds.** Move `SFX_CURSOR`, open or do `SFX_ENTER`, back `SFX_EXIT`, change a value or open a menu `SFX_SETTING`, not possible `SFX_ERROR`. One sound for each press, no sound without one, and everything can be understood without sound.
- **Found again.** The page in `docs` that explains it changes in the same branch, with the same words as on the screen.
