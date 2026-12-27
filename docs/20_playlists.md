[Back to the index](./00_index.md)
# Playlists

A playlist is a small text file that lists games. It opens like a folder. The games stay where they are, so one game can be in many playlists and still has one save.

![The folder with the example playlists](images/setup-playlists.webp)

## The ones you get
Playlists of game codes or rules need a list of your games. In this version the [setup tool](./10_getting_started_sd.md#the-setup-tool) makes it. The tool also puts these in the folder `Playlists`. They only show the games you have. One without any of your games is left out until you add some.

| Playlist | What it shows |
| --- | --- |
| Start Here | Twelve games that show what the console is about, as a grid of covers |
| Couch Party Night | Four players, and nobody has to know the rules first |
| Couch Co-op | Two or more players on the same side |
| Story Night | Something to follow from one evening to the next, with a theme of its own |
| One More Try | Scores, lap times and stacks of blocks |
| Quiet Evening | Slow games for one person |
| Hidden Gems | Good games that most people walked past |
| Strange Games | The ones you have to describe twice |
| Expansion Pak | Games that need it, then games that look or run better with it |
| Racing for Four | Fills itself: racing games for four players |
| The First Two Years | Fills itself: everything from 1996 and 1997 |
| Surprise Me | Fills itself: platformers in a new order each time |

Change them or delete them as you like. The setup tool does not bring back what you deleted, and does not overwrite what you changed.

## Make your own
Open a text editor, write one game per line, and save the file as `Friday.m3u` anywhere on the card outside the folder `menu`.

```
/Racing/Mario Kart 64 (USA).z64
/Racing/F-Zero X (USA).z64
/mario.z64
```

A path that starts with `/` counts from the top of the card. Without it, the path counts from the folder of the playlist. Upper and lower case do not matter. The order in the file is the order on the screen.

You can also name a game by its game code. Then it does not matter what the file is called or where it is:

```
#SC64_GAME=NKTE Mario Kart 64
#SC64_GAME=CLBE,NLBP Mario Party
```

The menu takes the version you have, from any region. What follows the code is only for you to read. If a game has different codes in different regions, write them with commas. While the menu still [looks at your games](./31_file_browser.md#the-list-of-your-games), some can be missing. You find the codes in `games.json`, in the folder `tools/setup` of the source.

The menu itself can't make a playlist. For a quick list on the console, use the favorites: press `R` on a game in any list.

## Playlists that fill themselves
Write rules in place of games. The menu looks through the card and shows every game that fits all of them. New games show up on their own.

```
#SC64_FILTER_GENRE=Racing
#SC64_FILTER_PLAYERS=>=4
#SC64_SMART_SORT=TITLE
```

| Rule | Example |
| --- | --- |
| `#SC64_FILTER_GENRE` | `Racing` |
| `#SC64_FILTER_PLAYERS` | `4`, `2-4`, `>=3`, `<=2` |
| `#SC64_FILTER_YEAR` | `1998`, `1996-1997`, `>=2000` |
| `#SC64_FILTER_PUBLISHER` | `Nintendo` |
| `#SC64_FILTER_DEVELOPER` | `Rare` |
| `#SC64_FILTER_SERIES` | `Zelda` |
| `#SC64_FILTER_TITLE` | `Mario` |
| `#SC64_FILTER_DESCRIPTION` | `snow` |
| `#SC64_FILTER_MODES` | `Battle` |
| `#SC64_FILTER_REGION` | `USA`, `PAL`, `JPN` |
| `#SC64_FILTER_AGE` | `<=10` |
| `#SC64_SMART_SORT` | `Title`, `Year`, `Publisher`, `Random` |
| `#SC64_SMART_ROOT` | `/N64 - USA`, to look only in this folder |

A text fits when it is anywhere in the entry, so `Racing` also finds `Action,Racing`. The facts come from the descriptions on the card. A game without a year does not fit a rule about years.

The list opens at once if the [setup tool](./10_getting_started_sd.md) ran after you added your games. It knows what the texts said when the tool ran, so run it again after changing one. The rules `DESCRIPTION`, `MODES` and `AGE` have to read every game, which takes about 10 seconds for 360 games.

Games that you list in the same file come first.

## Give it a look of its own
These lines change the menu while the playlist is open. Everything goes back when you leave it.

| Line | What it does |
| --- | --- |
| `#SC64_VIEW=GRID` | Opens as a grid of covers. `LIST` opens as a list. |
| `#SC64_THEME=Nord` | Uses a theme from the settings |
| `#SC64_BG=/menu/backgrounds/snow.png` | Shows a background picture, only in the look Classic |
| `#SC64_BGM=/menu/music/calm.mp3` | Plays music, `.mp3` or `.wav64` |
| `#SC64_VIZ_STYLE=Bars` | `Bars`, `Pulse`, `Sunburst` or `Oscilloscope` behind the list |
| `#SC64_VIZ_INTENSITY=Subtle` | `Subtle`, `Normal` or `Full` |
| `#SC64_TEXT_PANEL=On` | Puts a dark panel behind the text, or `Off` |
| `#SC64_TEXT_PANEL_ALPHA=160` | How dark the panel is, 0 to 255 |
| `#SC64_SCREENSAVER_LOGO=/menu/screensavers/me.png` | The logo of the DVD screensaver |

Other lines that start with `#` are comments.

A text file with the same name and an underscore in front, such as `_Friday.txt` next to `Friday.m3u`, shows up as the first entry. Use it for house rules.

## Playlists and Discover
Discover suggests a game more often when it is in a playlist of the folders `Playlists`, `Custom`, `Fun`, `History` or `Ranked`. Put lists that hold everything, such as one per genre, in a folder of their own inside. Those don't count.
