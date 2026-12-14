/*
 * Last Modified: Dec 30, 1990
 */
/*
 * save and restore routines
 *
 */

#include <ctype.h>
#include <errno.h>
#include <sys/stat.h>
#include <fcntl.h>
#include "rogue.h"

typedef struct stat STAT;

extern char version[], *strerror();
#include <errno.h>

STAT sbuf;

struct wb { int w1, w2, w3, w4; };	/* a word, as putword() writes it */
static int wordfail;			/* getword() could not read one */

/*
 * save_it:
 *	Ask where to save the game, and write it there.  save_game() in
 *	rg.c is the save command, and calls this.
 */
save_it()
{
    register int savefd;
    register int c;
    char buf[2*LINELEN];

    /*
     * get file name
     */
    mpos = 0;
    if (file_name[0] != '\0') {
	msg("Save file (%s)? ", file_name);
	do {
	    c = readchar();
	    if (c == ESCAPE) {
		msg("");
		return(0);
	    }
	} while (c != 'n' && c != 'N' && c != 'y' && c != 'Y');
	mpos = 0;
	if (c == 'y' || c == 'Y')
	    goto gotfile;
    }

    do {
	msg("File name: ");
	mpos = 0;
	buf[0] = '\0';
	if (get_str(buf, cw) == QUIT) {
	    msg("");
	    return FALSE;
	}
	strcpy(file_name, buf);
gotfile:
	wclear(hw);
	wmove(hw, LINES-1, 0);
	wrefresh(hw);
	if ((savefd = save_open()) == -1)
	    msg(strerror(errno));	/* fake perror() */
    } while (savefd == -1);

    /*
     * write out encrpyted file
     */
    if (save_file(savefd) == FALSE) {
	msg("Cannot create save file.");
	unlink(file_name);
	return(FALSE);
    }
    return TRUE;
}

/*
 * save_open:
 *	Make the file to save the game in, new, and closed to everyone
 *	but the player.  A regular file in the way is removed first, and
 *	anything else there makes it fail.
 */
save_open()
{
    STAT sb;

    if (stat(file_name, &sb) >= 0 && (sb.st_mode & S_IFMT) == S_IFREG)
	unlink(file_name);
    return open(file_name, O_WRONLY|O_CREAT|O_EXCL, 0400);
}

save_file(savefd)
register int savefd;
{
    register bool ok;

    wmove(cw, LINES-1, 0);
    wrefresh(cw);
    ok = rg_save(savefd);
    return (close(savefd) == 0 && ok);
}

restore(file, envp)
register char *file;
char **envp;
{
    register int infd;
    extern char **environ;
    char buf[2*LINELEN];
    STAT sbuf2;
    long getword();

    if (strcmp(file, "-r") == 0)
	file = file_name;
    if ((infd = open(file, O_RDONLY|O_NONBLOCK)) < 0
	|| fstat(infd, &sbuf2) < 0) {
	perror(file);
	return FALSE;
    }

    fflush(stdout);
    if (encread(buf, strlen(version) + 1, infd) != strlen(version) + 1
	|| strcmp(buf, version) != 0) {
	printf("Sorry, saved game is out of date.\n");
	return FALSE;
    }

    /*
     * encwrite() puts two words before what it is given, the second
     * of them its length, and one after.  encread() goes by the
     * checksum only when the length is what it read, so a file whose
     * length is not what it holds is refused here.
     */
    lseek(infd, 0L, 0);
    (void) getword(infd);
    if (getword(infd) != sbuf2.st_size - 3 * (long) sizeof (struct wb)) {
	printf("Sorry, saved game is damaged.\n");
	return FALSE;
    }
    lseek(infd, 0L, 0);
    if (!rg_load(infd, (long) sbuf2.st_size - 3 * (long) sizeof (struct wb)))
	return FALSE;

    /*
     * we do not close the file so that we will have a hold of the
     * inode for as long as possible; defeat multiple restarting from
     * the same place
     */
    if (!rg_checking()) {
	if (sbuf2.st_nlink != 1 || (lstat(file, &sbuf) >= 0 &&
	    (sbuf.st_mode & S_IFMT) == S_IFLNK)) {
	    printf("Cannot restore from a linked file\n");
	    return FALSE;
	}
    }

    environ = envp;
    if (file != file_name && strlen(file) < LINELEN)
	strcpy(file_name, file);

    return rg_play(file, infd, sbuf2.st_mtime);
}

/*****************************************************************
 *
 *           encwrite, encread: encoded read/write routines
 *
 * The encwrite/encread routines implement a synchronous stream Vernam
 * cipher using a linear congruential random number generator to
 * simulate a one-time pad.  The random seed is encoded and stored in
 * the file using data diffusion (putword,getword).
 *
 * Usage:
 *	encwrite (start, size, outfd);
 *	unsigned char *start; long size; int outfd;
 *
 *	encread (start, size, infd);
 *	unsigned char *start; long size; int infd;
 *
 * HISTORY
 *
 * 07-May-86  Michael Laman (laman) at NCR Rancho Bernardo
 *	Modified for UltraRogue.  Removed all uses of standard I/O from
 *	data encryption routines.  This is most portable solution around
 *	a bug of limiting how many times a game may be saved.
 *
 * 03-Mar-85  Michael Mauldin (mlm) at Carnegie-Mellon University
 *	Modified for UltraRogue.  Allowed multiple encwrites to a file by
 *	removing lseek calls and computing checksum while reading.
 *
 * 20-Dec-82  Michael Mauldin (mlm) at Carnegie-Mellon University
 *	Created as a replacement for the encwrite/encread in
 *	Rogue 5.2, which are very easily broken.
 *
 *****************************************************************/

/* Constants for key generation */
# define OFFSET		667818L
# define MODULUS	894871L
# define MULT		2399L
# define ENCHAR		((unsigned char) ((seed= ((seed*MULT+OFFSET)%MODULUS)) >> 10))

/* Constants for checksumming */
# define INITCK		1232531L
# define CKMOD		6506347L

/*****************************************************************
 * Encwrite: write a buffer to a file using data encryption
 *****************************************************************/

encwrite (start, size, outfd)
register unsigned char *start;
long size;
int outfd;
{
  register unsigned char *buf_p, *end_p;
  register int ch;
  register long cksum = INITCK, cnt, seed;
  char buffer[512 * 20];

  srandom (time ((long *) 0));	/* Build a random seed */
  seed = (random () & 0x7fff);
  
  putword (seed, outfd);			/* Write the random seed */
  putword (size, outfd);			/* Write the file length */

# ifdef DEBUG
  fprintf (stderr, "Encwrite: size %ld, seed %ld.\n", size, seed);
# endif

  /* Now checksum, encrypt, and write out the buffer. */
  while (size)
  {
    buf_p = (unsigned char *) buffer;
    cnt = min(size, sizeof buffer);
    end_p = (unsigned char *) &buffer[cnt];
    while(buf_p < end_p) {
	cksum = ((cksum << 8) + (ch = *start++)) % CKMOD;
	*buf_p++ = ch ^ ENCHAR;
    }
    if(write(outfd, buffer, cnt) != cnt)
	return 0;
    size -= cnt;
  }

  putword (cksum, outfd);			/* Write out the checksum */

# ifdef DEBUG
  fprintf (stderr, "Checksum is %ld.\n", cksum);
# endif
  return 1;
}

/*****************************************************************
 * Encread: read a block of encrypted text from a file descriptor
 *****************************************************************/

encread (start, size, infd)
register unsigned char *start;
long size;
int infd;
{ register int length, ch;
  int stored;
  long seed, cnt, getword(), cksum = INITCK;

  wordfail = 0;
  seed = getword (infd); 
  stored = getword (infd);  
  if (wordfail)					/* The file cannot be read */
    return (-1);

# ifdef DEBUG
  fprintf (stderr, "Encread: size %ld, seed %ld, stored %ld.\n", 
	   size, seed, stored);
# endif
  
  if ((length = read (infd, start, (int) min (size, stored))) > 0)
  { for (cnt = length; cnt--; ) 
    { ch = (unsigned char) (*start++ ^= ENCHAR);
      cksum = ((cksum << 8) + ch) % CKMOD;
    }
  
    if ((length == stored) && (getword (infd) != cksum))
    {
# ifdef DEBUG
      fprintf (stderr, "Computed checksum %ld is wrong.\n", cksum);
# else
      fprintf (stderr, "Sorry, file has been touched.\n");
# endif
      while (length--) *--start = '\0';		/* Zero the buffer */
    }
  }
  
  return (length);
}

/*****************************************************************
 * putword: Write out an encoded int word
 *****************************************************************/

putword (word, file)
long word;
int file;
{ struct wb w;

  w.w1 = rand ();  
  w.w2 = rand ();  
  w.w3 = rand ();  
  w.w4 = w.w1 ^ w.w2 ^ w.w3 ^ word;
  
  return write (file, (char *) &w, sizeof w);
}

/*****************************************************************
 * getword: Read in an encoded int word
 *****************************************************************/

long
getword (fd)
int fd;
{ struct wb w;
  register int n;

  if ((n = read (fd, (char *) &w, sizeof w)) == sizeof w)
    return (w.w1 ^ w.w2 ^ w.w3 ^ w.w4);
  if (n < 0)
    wordfail = 1;
  return (0);
}
