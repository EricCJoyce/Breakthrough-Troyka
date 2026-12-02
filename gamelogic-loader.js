/* Filter a known, nonfatal Emscripten startup diagnostic. */
function gamelogicPrintErr(message)
  {
                                                                    //  Nawet pan Kochmanski otrzymuje to ostrzezenie! Zablokuj.
    if(message === 'warning: unsupported syscall: __syscall_prlimit64')
      return;
    console.warn(message);
  }

/* Instantiate independent gameplay and planning engines. */
async function createGameLogicPair()
  {
    const [gamelogic, planning] = await Promise.all( [GameLogic({printErr: gamelogicPrintErr}), GameLogic({printErr: gamelogicPrintErr})] );
    return {gamelogic: gamelogic, planning: planning};
  }
