# Changelog

## v1.0.4

**Progress**
- The house in Fazbear Hills can be entered after Security is beaten, with its room from the PC version (issue #3)
- Old Man Consequences: Freddy can go into the lake. As on the PC: stand at the top shore and press left and right again and again
- Tents and doors open at once instead of after two seconds of walking into them

**Battles**
- Faster heavy battles: the map under a battle is no longer drawn, and a slow moment no longer makes the next ones slower
- The background comes in as three bars, as on the PC
- "Victory!" waits until your last attack is over, Mimic Ball included; bytes stop attacking once the battle is won
- Eye Beam hits the enemy it aims at
- A new challenger no longer shows the previous enemy for a moment
- After running from a battle, the D-pad no longer counts as holding RUN in the next one

**Picture**
- Screen effects are smooth instead of blocky, with the same strength
- No dark line between the ground tiles
- The light in the mines follows Freddy to the edges of the map
- Title and save screens fade to black
- Fewer stutters when something appears for the first time; small scenes show their background, speaker and text box together
- Frame rate never goes above 60

**Controls**
- JOYSTICK OFF also hides MAP (SELECT still opens the map), and the hidden joystick no longer reacts to touch

**From the PC version** (data tool with the PC `.exe`)
- Clock ending
- Music of Blacktomb Yard, Deep-Metal Mine, Pinwheel Circus and the two deeper glitched worlds, boss theme, all areas of Freddy in Space
- Gun sounds of Freddy in Space, four voice lines of Foxy Fighters, noises of the Chipper scene

**Sound**
- Chica's Magic Rainbow: her line after turning the voices off is heard to its end

## v1.0.3

- Much faster battles: the game logic does the same work about 7 times quicker (with several Munchies on screen, about 9 times)
- Munchies works as it should: they drop onto the enemies and bite until they are done
- Birds fly across the map in world 1
- foxy.exe: Foxy's face appears at the end and fades away; the red wallpaper shows when the icon is clicked
- Defeated enemies fade out instead of vanishing
- The swirls of stunned enemies no longer stay on the victory screen
- Rainbow Adventure: the VOICES box (touch it or press Triangle) and the timer from the PC version; letting go of the jump button ends the jump at once
- Freddy in Space: no more red lines at the edges of the screen
- Pictures sit on whole screen pixels everywhere, with no seam at their right edge
- The map stays open while you walk; SELECT closes it
- Shops, minigames and other small screens load all their pictures ahead (fewer stutters)

## v1.0.2

- **PC OPTIONS** (NEW GAME / CONTINUE screen and pause menu): a switch for everything taken from the PC version - intro, ending scene, animations, effects, dialogue, music, platforms, map layout - and SHOW FPS
- PC intro before the title screen (off / first start / always; START skips it)
- PC ending scene after Chica's Magic Rainbow
- Beating Chica's Magic Rainbow now counts for the fourth trophy on the save slot, as on the PC
- Update 2 voices and sounds are heard (Chica's Magic Rainbow, Souldozer, foxy.exe and more); the port did not load them before
- Switching PC animations on or off takes effect at once, in battles and on the map (characters no longer freeze)
- Smoother battles, most of all the first one: pictures are read in the background, and the party's animations are ready before the battle starts
- Jumpscare shows its swirl over every enemy; other effects also appear on everyone they hit
- Foxy Fighters: the game no longer gets stuck before Souldozer with only pink enemies appearing (issue #2)
- PC EFFECTS (on by default): the PC version's screen effects - the tilted map, the warped glitched world, the tunnels, foxy.exe and Freddy in Space
- Data tool with the PC .exe: the PC version's dialogue for 8-bit Fredbear and the endings
- JOYSTICK OFF also puts PARTY / CHIPS / BYTES / SAVE in the bottom-left corner, as on the PC
- Freddy in Space: Square fires (tap or hold), Down crouches
- Rainbow Adventure: the four platforms only the PC version had
- Static in the tunnels covers the whole screen; objects that follow a path stay where the game puts them
- Scenery sits on whole screen pixels (no gaps between tiles)
- Shots leave from the gun and fly where they should: Freddy in Space, Foxy Fighters (enemies, Souldozer) and every attack in Rainbow Adventure
- Glitched world enemies have their negative colors; enemies flash when hit in the minigames
- Party select: a tap counts even while another finger rests on the screen
- Party select: a character's preview starts at once the first time you pick it
- Pause menu: SHOW FPS on/off (top-left corner)
- Token count sits inside its box in the shops

## v1.0.1

- Walk diagonally
- SELECT opens and closes the map
- Running from a battle no longer counts as a win (no victory theme, no unlock)
- Jingles and clicks are no longer cut off when the world music changes
- Loading a save from the menu starts you in world 1
- Jump with ✕ in Rainbow Adventure and Freddy in Space; a short press gives a short jump
- DeeDee's fishing works with buttons (left / right, ✕ drops)
- Joystick OFF also hides the JUMP button
- Pizza Wheel (and other contact attacks) hit once per contact instead of every frame: correct damage, far fewer effects on screen
- Data tool with the PC .exe: full-length music (shop, dungeons, victory and more) instead of the short Android cuts

## v1.0.0

First release.

- Full FNaF World (Android 1.0) on the PS Vita: overworld, battles, chips, bytes, shops, party select, dungeons
- Optional extra animations from the PC version (enemies, party, challengers, shopkeepers), switchable in the pause menu
- Pause menu (START): Resume, PC animations on/off, on-screen joystick on/off, Quit to title
- Physical buttons: walk, three attacks, switch party, run, continue dialogue
- Port credit on the title screen
- Data tool for Windows, Mac, Linux and Android (Termux), with your own LiveArea icon, background and start button
- VITA OPTIONS button visible on the NEW GAME / CONTINUE screen, unlocked in v2.0

## v2.0 (planned)

- Vita Options: auto battle, fast battles, enemy HP bars, frame skip, loading icon, port credit
- Fazpedia: enemies, bosses and challengers with moves, HP and where you met them
- Statistics and 12 trophies
