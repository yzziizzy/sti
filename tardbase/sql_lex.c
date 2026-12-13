


#include "tardbase.h"


// out must be big enough, at least as big as in+1 just to be safe
// appends a null to out, but is also null-safe
static char decode(char** s, int* curChar) {

	char c = **s;
	
	if(c == '\\') {
		(*s)++;
		(*curChar)++;
		switch(**s) {
			case '\'': return '\'';  
			case '"': return '"';  
			case '`': return '`';  
			case '?': return '?';  
			case '0': return '\0';  
			case 'r': return '\r';  
			case 'n': return '\n'; 
			case 'f': return '\f'; 
			case 'a': return '\a'; 
			case 'b': return '\b'; 
			case 'v': return '\v'; 
			case 't': return '\t'; 
			case 'x': 
				// TODO: parse hex code
				return '?';
			case 'U':
				// TODO parse longer unicode
			case 'u': 
				// TODO: parse unicode
				return '?';
			// TODO: parse octal
				
			default:
				return '?';
		}
	}

	return c;
}




typedef struct {
	char* s;
	int curChar;
	int curLine;
	char* fileName;
	
	SQLTokenList out;
} lexer_context;




char const * const SQL_TOK__names[SQL_TOK__MAX_VALUE] = {
	#define X(a, ...) [SQL_TOK_##a] = #a,
		SQL_TOKEN_TYPE_LIST(X)
	#undef X
};

enum {
	#define X(a, ...) SQL_TOK_KW_##a,
		SQL_TOKEN_KEYWORD_LIST(X)
	#undef X
	SQL_TOK_KW__MAX_VALUE
};

extern char const * const SQL_TOK_KW__names[SQL_TOK_KW__MAX_VALUE];
char const * const SQL_TOK_KW__names[SQL_TOK_KW__MAX_VALUE] = {
	#define X(a, ...) [SQL_TOK_KW_##a] = #a,
		SQL_TOKEN_KEYWORD_LIST(X)
	#undef X
};



#define nextChar(...) do {\
	if(*ctx->s == 0) { \
		panic("unexpected EOL at %s:%d:%d", ctx->fileName, ctx->curLine, ctx->curChar); \
		return __VA_ARGS__; \
	}\
	if(*ctx->s == '\n') { \
		ctx->curLine++; \
		ctx->curChar = 0; \
	} \
	ctx->curChar++; \
	ctx->s++; \
} while(0)



static void new_tok(lexer_context* ctx, sql_token_t type) {
	VEC_push(&ctx->out, (SQLToken){.type = type});
	nextChar();
}
static void new_tok2(lexer_context* ctx, SQLToken tok) {
	VEC_push(&ctx->out, tok);
}

static void lex_root(lexer_context* ctx) {
	
	
	while(1) {
		switch(*ctx->s) {
			case 0: // end
			case ';': // end
				return;
				
			case ' ': // whitespace
			case '\t': // whitespace
			case '\r': // EOL, validate then return
			case '\n': // EOL, validate then return
				nextChar();
				// TODO: validations	
				break;
			
				
			case '/': // comment
				if(ctx->s[1] == '*') { // multiline
					nextChar();
					nextChar();
					while(ctx->s[0] != '*' && ctx->s[1] != '/') {
						if(*ctx->s == '\0') return; // unterminated comments are ok
						nextChar();
					}
					nextChar();
					nextChar();
				}
				else if(ctx->s[1] == '/') { // single
					nextChar();
					nextChar();
					while(*ctx->s != '\n') {
						if(*ctx->s == '\0') return; // unterminated comments are ok
						nextChar();
					}
					nextChar();
				}
				else {
					new_tok(ctx, SQL_TOK_slash);
				}
				break;
			
			
			case ',': new_tok(ctx, SQL_TOK_comma); break;
			case '-': new_tok(ctx, SQL_TOK_minus); break;
			case '+': new_tok(ctx, SQL_TOK_plus); break;
			case '*': new_tok(ctx, SQL_TOK_star); break;
			case '%': new_tok(ctx, SQL_TOK_pct); break;
			case '^': new_tok(ctx, SQL_TOK_caret); break;
			case '!': new_tok(ctx, SQL_TOK_bang); break;
			case '=': new_tok(ctx, SQL_TOK_eq); break;
			case '>': new_tok(ctx, SQL_TOK_gt); break;
			case '<': new_tok(ctx, SQL_TOK_lt); break;
			case '(': new_tok(ctx, SQL_TOK_lparen); break;
			case ')': new_tok(ctx, SQL_TOK_rparen); break;
			
			
			case '.':
				if(ctx->s[1] < '0' || ctx->s[1] > '9') {
					new_tok(ctx, SQL_TOK_dot); // not part of a number
					break;
				}
				// fallthrough
			
			case '0': case '1': case '2': case '3': case '4':
			case '5': case '6': case '7': case '8': case '9': {
				int lenf = strspn(ctx->s, ".0123456789xXbB");
				int lenn = strspn(ctx->s, "0123456789xXbB");
				if(lenf != lenn) {
					double d = strtod(ctx->s, NULL);
					new_tok2(ctx, (SQLToken){.type = SQL_TOK_Double, .dbl = d});
					
					ctx->s += lenf;
					ctx->curChar += lenf;
				}
				else {
					u64 n = strtoul(ctx->s, NULL, 0);
					new_tok2(ctx, (SQLToken){.type = SQL_TOK_Uint, .uint = n});
					ctx->s += lenn;				
					ctx->curChar += lenn;				
				}
				
				break;
			}
			
			case '`':
			case '"':
			case '\'': {
				char q = *ctx->s;
				nextChar();
				
				// find max length
				int len, i;
				for(len = 0; (ctx->s)[len] && (ctx->s)[len] != q && (ctx->s)[len - 1] != '\\'; len++);
				
				char* str = malloc(len + 1);
				
				i = 0;
				while(*ctx->s && *ctx->s != q && *(ctx->s - 1) != '\\') {
					str[i] = decode(&ctx->s, &ctx->curChar);
					nextChar();
					i++;
				}
				
				if(*ctx->s == q) nextChar(); // skip the closing quote
				
				str[i] = '\0';
				
				if(q == '`') {
					new_tok2(ctx, (SQLToken){.type = SQL_TOK_ID, .str = str});
				}
				else {
					new_tok2(ctx, (SQLToken){.type = SQL_TOK_String, .str = str});
				}
				break;
			}
			
			default:
				if(
					(*ctx->s >= 'a' && *ctx->s <= 'z') 
					|| (*ctx->s >= 'A' && *ctx->s <= 'Z') 
					|| *ctx->s == '_' 
				) {
					// identifier
					int len = strspn(ctx->s, "abcdefghijklmnopqrstuvwxyz_ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
					if(len == 0) {
						fprintf(stderr, "tardbase: unexpected end of input parsing literal at %s:%d:%d\n", ctx->fileName, ctx->curLine, ctx->curChar);
						return;
					}
					
					#define X(a, ...) \
						if(0 == strncasecmp(ctx->s, #a, len) && len == strlen(#a)) { \
							new_tok(ctx, SQL_TOK_##a); \
							ctx->curChar += len - 1; \
							ctx->s += len - 1; \
							break; \
						}
						
						SQL_TOKEN_KEYWORD_LIST(X)
					#undef X
					
					char* str = strndup(ctx->s, len);
					new_tok2(ctx, (SQLToken){.type = SQL_TOK_ID, .str = str});
					
					ctx->curChar += len; 
					ctx->s += len;
					break;
				}
				
				panic("unhandled string in lexer");
			
		}
	}
	
}


SQLTokenList lex_sql(char* source) {
	lexer_context ctx = {
		.s = source,
		.curChar = 1,
		.curLine = 1,
		.fileName = "-file-",
	};

	lex_root(&ctx);
	
	VEC_push(&ctx.out, (SQLToken){.type = SQL_TOK_semi});
	VEC_push(&ctx.out, (SQLToken){.type = SQL_TOK_EOF});
//	
//	VEC_EACHP(&ctx.out, i, t) {
//		if(t->type == SQL_TOK_ID) {
//			dbg("%ld: %s (%s)", i, SQL_TOK__names[t->type], t->str);
//		}
//		else {
//			dbg("%ld: %s", i, SQL_TOK__names[t->type]);
//		}
//	}
//	
	return ctx.out;
}



