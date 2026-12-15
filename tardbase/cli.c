
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <termios.h>
#include <time.h>
#include <fcntl.h>
#include <sys/ioctl.h>

#include "tardbase.h"


typedef struct Cmd {
	char* sql;
	char* inputFile;
//	char* outputTables;
	char* outputFile;
} Cmd;


// we have to track the terminal soze to know when it scrolled and how much
int term_cols;
int term_rows;
struct termios oldTermios;

// unfuck the terminal if the program gets interrupted
static void sig_term_handler(int sig) {
	printf("\nBye.\n\e[?25h"); // show the cursor again
	// return to normal terminal
	tcsetattr(0, TCSANOW, &oldTermios);
	exit(1);
}

static void sig_int_handler(int sig) {
	printf("\nBye.\n\e[?25h"); // show the cursor again
	// return to normal terminal
	tcsetattr(0, TCSANOW, &oldTermios);
	exit(1);
}

static void sig_winch_handler(int sig) {
	struct winsize w;
	ioctl(STDOUT_FILENO, TIOCGWINSZ, &w);
	term_cols = w.ws_col;
	term_rows = w.ws_row;
}

	
char inputBuffer[1024];
int inputCursor = 0;

void move_to(int c, int r) {
	printf("\e[%d;%dH", r, c);
} 

void print_window_text(int t, int l, int w, int h, char* s, int slen) {
	
	// clear the area
	for(int r = t; r < t + h; r++) {
		move_to(l, r);
		for(int i = 0; i < w; i++) fputc(' ', stdout);
	}
	
	// start writing
	int c = 0;
	int r = 0;
	move_to(l, t);
	for(int i = 0; i < slen; i++) {
		fputc(s[i], stdout);
		
		c++;
		if(c > w || c + l > term_cols) {
			r++;
			c = 0;
			if(r > h || r + t > term_rows) break;
			move_to(l + c, t + r);
		}
	}
	
}

void print_opts(int index) {
	
	move_to(1, 1);
//	printf("\e(0jklmnqtuvqx\u2591");
//	printf("\e(B");
	
	
	print_window_text(5, 5, 10, 10, inputBuffer, inputCursor);
	
	move_to(0, term_rows);
	printf("\r\e[K\e[A\e[K");
	
	for(int i = 0; i < term_cols - 1 && i < inputCursor; i++) {
		if(!isprint(inputBuffer[i])) break;
		fputc(inputBuffer[i], stdout);
	} 

	printf("\r\e[B");
	
	if(index == 0) {
		printf(">quit  tables  baz");
	}
	if(index == 1) {
		printf(" quit >tables  baz");
	}
	if(index == 2) {
		printf(" quit  tables >baz");
	}
	
}


void print_text_line_scrolling(int c, int r, int w, int* state, char* s) {
	
	move_to(c, r);
	
	int len = strlen(s + *state);
	
	for(int i = *state, j = 0; i < len && j < w; i++, j++) {
		fputc(s[i], stdout);
	}
	
}
	
int print_table_list(int c, int r, int w, int h, int* cursor, TardbaseDB* db) {
	
	int rr = r;
	HT_EACH(&db->tables, name, TardbaseTable*, tab) {
		print_window_text(c + 1, rr, w - 1, 1, name, strlen(name));
		
		
		
		rr++;
		if(rr > r + h) break;
	}
	
	
	return 0;
}


void start_interactive(TardbaseDB* db) {
	signal(SIGWINCH, sig_winch_handler);
	signal(SIGTERM, sig_term_handler);
	signal(SIGINT, sig_int_handler);
		
	
	sig_winch_handler(0);
	dbg("cols: %d", term_cols);
	
	struct termios newTermios;

	// unbuffered output. run the terminal commands immediately.
	setvbuf(stdout, NULL, _IONBF, 0);

	// full unbuffered input mode
	tcgetattr(0, &oldTermios);
	newTermios = oldTermios;
	newTermios.c_lflag &= (~ICANON & ~ECHO);
	tcsetattr(0, TCSANOW, &newTermios);
	
	int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
	fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK);
	
	for(int i = 0; i < term_rows - 1; i++) {
		printf("\n");
	}
	
	printf("\e[?25l"); // hide cursor
	
	int index = 0;
	print_opts(index);
	int inEscape = 0;
	int inCSI = 0;

	double counter = 0;
	
	
	while(1) {
		
		while(1) {
			int state = (int)(counter * 2) % 10;
			print_text_line_scrolling(30, 3, 10, &state, "abcdefghijklmnopqrstuvwxyz");
		
			char c;
			int br = read(STDIN_FILENO, &c, 1);
			if(br <= 0) {
				struct timespec tm = {.tv_sec = 0, .tv_nsec = 1000*1000*16};
				nanosleep(&tm, NULL);
				counter += .016;
				continue;
			}
			
			

			
			if(inEscape) {
				if(c == '[') {
					inCSI = 1;
				}
				inEscape = 0;
			}
			else if(inCSI) {
				if(c >= 0x30 && c <= 0x3f) {
					// param bytes
				}
				else if(c >= 0x20 && c <= 0x2f) {
					// intermediate bytes
				}
				else if(c >= 0x40 && c <= 0x7e) {
					// final byte
					
					//A cursor up
					//B cursor down
					
					if(c == 'C') { // cursor right
						index = (index + 1) % 3;
						print_opts(index);
					}
					else if(c == 'D') { // cursor left
						index = (index + 2) % 3;
						print_opts(index);
					}
					
					inCSI = 0;
				}
			}
			else { // normal chars
				if(c == '\e') inEscape = 1;
				else if(c == '\n') { // enter
//					printf("linefeed\n");
//					print_opts(index);
					if(index == 0) goto DONE;
				}
				else if(isprint(c)) {
					inputBuffer[inputCursor++] = c;
					print_opts(index);
				}
				else {
//					if(isprint(c)) printf("%c", c);
				}
			}
		}
	}
DONE:
	
	
	
	
	printf("\e[?25h\n"); // show cursor
	
}
	
int main(int argc, char* argv[]) {
	VEC(Cmd) cmds = {};
	
	bool hasInput = 0;
	
	
	#define check_next_arg(...) \
		if(argc <= ai++) { \
			fprintf(stderr, __VA_ARGS__); \
			exit(1); \
		}
	
	
	for(int ai = 1; ai < argc; ai++) {
		char* a = argv[ai];
		
		if(a[0] == '-') {
			if(a[1] == '-') {
			
			}
			else if(a[1] == 'q' && a[2] == 0) {
				check_next_arg("Expected query string after -q\n");
				
				VEC_push(&cmds, (Cmd){ .sql = argv[ai] });
			}
			else if(a[1] == 'i' && a[2] == 0) {
				check_next_arg("Expected input file path after -i\n");
				VEC_push(&cmds, (Cmd){ .inputFile = argv[ai] });
				hasInput = 1;
			}
			else if(a[1] == 'o' && a[2] == 0) {
//				check_next_arg("Expected output table name -o\n");
//				VEC_push(&cmds, (Cmd){ .outputTable = argv[++ai] });
				check_next_arg("Expected out file path after -o <table name>,...\n");
				VEC_push(&cmds, (Cmd){ .outputFile = argv[ai] });
			}
		}
		
	}
	
	
	
	TardbaseDB* db = pcalloc(db);
	TardbaseDB_Init(db);
	
	if(!hasInput) { // automatically load all local .tb files if no inputs are specified
		size_t numLocalFiles = 0;
		char** localFiles = read_whole_dir(".", FSU_EXCLUDE_HIDDEN, &numLocalFiles);
		
		for(int i = 0; i < numLocalFiles; i++) {
			if(strcmp("tb", path_ext(localFiles[i]))) continue;
			
			printf("Loading local file '%s'\n", localFiles[i]);
			
			TardbaseDB_ParseFile(db, localFiles[i]);
		}
	}
	
	

	// run all the clioptions in order
	VEC_EACHP(&cmds, i, cmd) {
		if(cmd->inputFile) {
			TardbaseDB_ParseFile(db, cmd->inputFile);
		}
		else if(cmd->sql) {
			TardbaseQuery query = {};
			if(TardbaseDB_ParseQuery(db, cmd->sql, &query)) {
				fprintf(stderr, "Query failed\n");
				exit(1);
			}
			
			TardbaseDB_ExecQuery(db, &query);
			
			if(query.results) {
				TardbaseDB_fPrintTable(query.results, stdout);
			}
	
			TardbaseDB_CleanupQuery(db, &query);
		}
		else if(cmd->outputFile) {
//			char** tables = str_split(cmd->outputTables, ',', NULL);
			TardbaseDB_WriteFile(db, cmd->outputFile);
		}
	}		
	
	VEC_free(&cmds);
	
	
	return 0;
	
	start_interactive(db);
	
	
	// return to normal terminal
	tcsetattr(0, TCSANOW, &oldTermios);
	
	
	
	return 0;
}

