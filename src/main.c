/*
 * Last Modified: Dec 29, 1990
 */
 /*
 * Rogue
 * Exploring the dungeons of doom
 * Copyright (C) 1980 by Michael Toy and Glenn Wichman
 * All rights reserved
 *
 */

#include <stdio.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/stat.h>
#include "rogue.h"
#include "score.h"

int fd_score = -1;		/* file descriptor the score file */

main(argc, argv, envp)
char **argv;
char **envp;
{
    register int x;
    register char *env;
    char *crypt(), *strrchr();
    int lowtime, fd;
    long now;
    struct stat sbuf, sbuf2;
	int rflag;

    for (x = 1; x < argc; x++) {
    	if (argv[x][0] != '-')
    	    break;
    	switch (argv[x][1]) {
    	    when 's':
		prscore = TRUE;
    	    when 'v':
		prversion = TRUE;
	    when 'r':
		rflag = TRUE;
	    otherwise:
		fprintf(stderr, "%s: Unknown option '%c'.\n",
		    argv[0], argv[x][1]);
		exit(1);
	}
    }
    if(!rflag) {
    	argc -= (x - 1);
    	argv += (x - 1);
    }

    /* Get default score file */
#ifdef SCOREFILE
    strcpy(score_file, SCOREFILE);
#else
    strcpy(score_file, "urogue.scr");
#endif

    while ((fd = open("/dev/null", 2)) >= 0 && fd < 3)
	continue;
    if (fd >= 3)
	close(fd);
    if (lstat(score_file, &sbuf) < 0
	|| (sbuf.st_mode & S_IFMT) != S_IFREG || sbuf.st_nlink != 1)
	fd_score = -1;
    else if ((fd_score = open(score_file, 2)) >= 0
	&& (fstat(fd_score, &sbuf2) < 0 || sbuf2.st_dev != sbuf.st_dev
	    || sbuf2.st_ino != sbuf.st_ino))
    {
	close(fd_score);
	fd_score = -1;
    }

    if ((env = getenv("OPTIONS")) != NULL)
	parse_opts(env);
    if (env == NULL || fruit[0] == '\0') {
	static char *funfruit[] = {
		"candleberry", "caprifig", "dewberry", "elderberry",
		"gooseberry", "guanabana", "hagberry", "ilama", "imbu",
		"jaboticaba", "jujube", "litchi", "mombin", "pitanga",
		"prickly pear", "rambutan", "sapodilla", "soursop",
		"sweetsop", "whortleberry"
	};

	srandom(1234);
	strcpy(fruit, funfruit[rnd(sizeof(funfruit)/sizeof(funfruit[0]))]);
     }

    /*
     * print scores
     */
    if (prscore) {
	waswizard = TRUE;
	score(0L, 0, SCOREIT, 0);
	exit(0);
    }

    /*
     * check for version option
     */
    if (prversion) {
	printf("UltraRogue Version %s.\n", release);
	exit(0);
    }

    if (argc == 2 && argv[1][0] != '\0' &&
	!restore(argv[1], envp)) /* Note: restore will now return */
	    exit(1);

    /*
     * A saved game being played back has the style of inventories, as
     * a digit, with its names, and a class there is none of was not
     * written by the game.  Any other notes the style there.
     */
    if (rg_playing()) {
	if (inv_text[0] < '0' + INV_SLOW || inv_text[0] > '0' + INV_CLEAR
	    || inv_text[1] != '\0' || char_type == C_MONSTER)
		rg_refuse("Sorry, saved game is damaged.");
	inv_type = inv_text[0] - '0';
    }
    else
	sprintf(inv_text, "%d", inv_type);

    /* put a copy of fruit in the right place */
    strcpy(fd_data[1].mi_name, fruit);

    lowtime = (int) time(&now);

    env = getenv("SEED");

    if (!rg_playing()) {
	if (env)
	    seed = atoi(env);
	else
	    seed = 0;

	if (seed > 0)
	    dnum = seed;
	else
	    dnum = lowtime;
    }

    if (wizard || env)
	printf("Hello %s, welcome to dungeon #%d", whoami, dnum);
    else
	printf("Hello %s, just a moment while I dig the dungeon...", whoami);
    fflush(stdout);
    srandom(dnum);

    init_things();			/* Set up probabilities of things */
    init_fd();				/* Set up food probabilities */
    init_colors();			/* Set up colors of potions */
    init_stones();			/* Set up stone settings of rings */
    init_materials();			/* Set up materials of wands */
    initscr();				/* Start up cursor package */
    if (LINES > NUMLINES)		/* the top left of a bigger screen */
	LINES = NUMLINES;
    if (COLS > NUMCOLS)
	COLS = NUMCOLS;
    if (LINES < 24 || COLS < 80)
    {
	endwin();
	printf("\nSorry, urogue needs a terminal with at least 24 lines and 80 columns.\n");
	exit(1);
    }
    init_names();			/* Set up names of scrolls */
    setup();

    /*
     * Set up windows
     */
    cw = newwin(LINES, COLS, 0, 0);
    mw = newwin(LINES, COLS, 0, 0);
    hw = newwin(LINES, COLS, 0, 0);

    waswizard = wizard;			/* set wizard flags */

    init_player();			/* look up things and outfit pack */

    resurrect = pstats.s_const;
    init_exp();				/* set first experience level change */
    init_flags();			/* set initial flags */
    wclear(hw);
    wrefresh(hw);
    new_level(POSTLEV);			/* Draw current level */
    /*
     * Start up daemons and fuses
     */
    start_daemon(doctor, (long) &player, AFTER);
    fuse(swander, 0, WANDERTIME, AFTER);
    start_daemon(stomach, 0, AFTER);
    start_daemon(runners, 0, AFTER);
    playit();
}

/*
 * setup:
 *	Put the terminal in the modes the game is played in
 */

setup()
{
#ifdef SIGXFSZ
    signal(SIGXFSZ, SIG_IGN);
#endif
    sprintf(prbuf, "%d", LINES);
    setenv("LINES", prbuf, 1);
    sprintf(prbuf, "%d", COLS);
    setenv("COLUMNS", prbuf, 1);
    cbreak();
    crmode();				/* Cbreak mode */
    noecho();				/* Echo off */
    nonl();
}

/*
 * playit:
 *	The main loop of the program.  Loop until the game is over,
 *	refreshing things and looking at the proper times.
 */

playit()
{
    char_type = player.t_ctype;
    player.t_oldpos = hero;
    oldrp = roomin(&hero);
    after = TRUE;
    while (playing)
	command();			/* Command execution */
    fatal("");
}

/*
 * fatal:
 *	Exit the program, printing a message.
 */

fatal(s)
char *s;
{
    if (rg_playing())		/* a file being played back is cut short */
	rg_refuse("Sorry, saved game was not played back.");
    clear();
    move(LINES-2, 0);
    printw("%s", s);
    wrefresh(stdscr);
    endwin();
    printf("\n");	/* So the cursor doesn't stop at the end of the line */
    exit(0);
}

/*
 * rnd:
 *	Pick a very random number.
 */

rnd(range)
register int range;
{
	return(range <= 0 ? 0 : (random() & 0x7fffffffL) % range);
}

/*
 * roll:
 *	roll a number of dice
 */

roll(number, sides)
register int number, sides;
{
    register int dtotal = 0;

    while(number--)
	dtotal += rnd(sides)+1;
    return dtotal;
}

