export const profiles = {
  cave: {
    title: 'Cave Story',
    archive: 'demo/dou_1006.zip',
    executable: 'doukutsu/Doukutsu.exe',
    resolution: '640x480',
    controls: 'Click the game to focus it and enable audio. Arrows move, Z jumps or confirms, and X fires.'
  },
  mindustry: {
    title: 'Mindustry',
    route: 'games/mindustry/',
    backend: 'TeaVM · WebGL',
    controls: 'Click the game to enable audio. Use the mouse to build and WASD to move.'
  },
  openttd: {
    title: 'OpenTTD',
    route: 'games/openttd/',
    backend: 'WebAssembly · SDL',
    controls: 'Click the game to enable audio. Use the mouse to build and the arrow keys to scroll.'
  }
};
