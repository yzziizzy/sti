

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
} parser_context;



#define nextChar(...) do {\
	if(*ctx->s == 0) { \
		dbg("unexpected EOL at %s:%d:%d", ctx->fileName, ctx->curLine, ctx->curChar); \
		return __VA_ARGS__; \
	}\
	if(*ctx->s == '\n') { \
		ctx->curLine++; \
		ctx->curChar = 0; \
	} \
	ctx->curChar++; \
	ctx->s++; \
} while(0)	
	



static void _consume_whitespace(parser_context* ctx, bool consume_newlines) {
	char** s = &ctx->s;
	
	while(1) {
		switch(*ctx->s) {
			case ' ': // whitespace
			case '\t': // whitespace
			case '\r': // EOL, validate then return
				nextChar();
				// TODO: validations	
				break;
			
			case '\n':
				if(consume_newlines) {
					nextChar();
					break;
				}
				else return;
				
			case '/': // comment
				nextChar();
				if(**s == '*') { // multiline
					nextChar();
					while(**s != '*' && **s != '/') {
						if(**s == '\0') return; // unterminated comments are ok
						nextChar();
					}
					nextChar();
					nextChar();
				}
				else if(**s == '/') { // single
					nextChar();
					while(**s != '\n') {
						if(**s == '\0') return; // unterminated comments are ok
						nextChar();
					}
					nextChar();
				}
				else {
					dbg("Broken comment at %s:%d:%d", ctx->fileName, ctx->curLine, ctx->curChar)
					return ;
				}
				break;
			
			default: 
				return;
		}
	}
}


#define CT (VEC_item(toks, *index))




#define consume_whitespace(...) do { \
	_consume_whitespace(ctx, 1); \
	if(!*ctx->s) { \
		panic("EOF") \
		return __VA_ARGS__; \
	} \
} while(0)

#define consume_line_whitespace(...) do { \
	_consume_whitespace(ctx, 0); \
	if(!*ctx->s) { \
		panic("EOF") \
		return __VA_ARGS__; \
	} \
} while(0)


static bool is_unquoted_safe(char* s) {
	return strlen(s) == strspn(s, "abcdefghijklmnopqrstuvwxyz_ABCDEFGHIJKLMNOPQRSTUVWXYZ-0123456789.");
}



// returns duped string
static char* parse_string(parser_context* ctx) {
	char* str = NULL;
	char* e;
	char q;
	int len, i;
	
	
	//check if it's not quoted
	if(*ctx->s != '"' && *ctx->s != '\'') {
		
//		e = strpbrk(*s, " \r\n\t,)");
		int len = strspn(ctx->s, "abcdefghijklmnopqrstuvwxyz_ABCDEFGHIJKLMNOPQRSTUVWXYZ-0123456789.");
		if(len == 0) {
			fprintf(stderr, "tardbase: unexpected end of input parsing literal at %s:%d:%d\n", ctx->fileName, ctx->curLine, ctx->curChar);
			return NULL;
		}
		
		str = strndup(ctx->s, len);
		ctx->curChar += len; 
		ctx->s += len;
		return str;
	}
	
	// handled quoted strings
	q = *ctx->s;
	nextChar(str);
	
	// find max length
	for(len = 0; (ctx->s)[len] && (ctx->s)[len] != q && (ctx->s)[len - 1] != '\\'; len++);
	
	str = malloc(len + 1);
	
	i = 0;
	while(*ctx->s && *ctx->s != q && *(ctx->s - 1) != '\\') {
		str[i] = decode(&ctx->s, &ctx->curChar);
		nextChar(str);
		i++;
	}
	
	if(*ctx->s == q) nextChar(str); // skip the closing quote
	
	str[i] = '\0';
	
	return str;
}


static TardbaseQueryCol parse_sql_col(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* query) {
	
	TardbaseQueryCol col = {};
	
	if(CT.type != SQL_TOK_ID) {
		return col;
	}
	
	col.colName = strdup(CT.str);
	*index += 1;
	
	if(CT.type == SQL_TOK_dot) {
		*index += 1;
		if(CT.type != SQL_TOK_ID) {
			panic("expected column name afer .");
		}
		
		col.tableName = col.colName;
		col.colName = strdup(CT.str);
		*index += 1;
	}
	
	if(CT.type == SQL_TOK_ID) {
		col.outName = strdup(CT.str);
		*index += 1;
	}
	else if(CT.type == SQL_TOK_AS) {
		*index += 1;
		
		if(CT.type == SQL_TOK_ID) {
			col.outName = strdup(CT.str);
			*index += 1;
		}
		else {
			panic("expected alias after AS")
		}
	}
	
	// try to find the right table for this column, if it exists
	if(VEC_len(&query->tables) > 0) {
		if(!col.tableName) {
			col.inputJoin = VEC_head(&query->tables);
		}
		else {
			col.inputJoin = TardbaseQuery_GetJoinByName(tdb, query, col.tableName);
		}
		
		if(col.inputJoin) {
			TardbaseColDef* cd = TardbaseTable_GetColDef(col.inputJoin->tab, col.colName);
			col.inputColIndex = cd->index;
		}
	}
	
	return col;
}



// expects the value to start on the current char
static TardbaseValue parse_sql_value(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {
	
	TardbaseValue val = {};
	
	switch(CT.type) {
		case SQL_TOK_Double:
			val.contentType = TB_TYPE_Double;
			val.dbl = CT.dbl;
			*index += 1;
			break;
			
		case SQL_TOK_Sint:
			val.contentType = TB_TYPE_SInt;
			val.sint = CT.sint;
			*index += 1;
			break;
			
		case SQL_TOK_Uint:
			val.contentType = TB_TYPE_UInt;
			val.uint = CT.uint;
			*index += 1;
			break;
	
		case SQL_TOK_String:
			val.contentType = TB_TYPE_String;
			val.str = strdup(CT.str);
			*index += 1;
			break;
			
		case SQL_TOK_FALSE:
		case SQL_TOK_TRUE:
			val.contentType = TB_TYPE_Bool;
			val.uint = CT.type == SQL_TOK_TRUE;
			*index += 1;
			break;
			
		case SQL_TOK_NULL:
			val.contentType = TB_TYPE_NULL;
			*index += 1;
			break;
	}
	
	return val;
}


// expects the value to start on the current char
static TardbaseQueryCond* parse_sql_col_or_value(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {
	TardbaseQueryCond* cond;
	
	TardbaseValue val = parse_sql_value(tdb, toks, index, queryOut);
	if(val.contentType != TB_TYPE_Invalid) {
		pcalloc(cond);
		cond->oper = TB_QUERY_COND_OPER_Value;
		cond->val = val;
	
		return cond;
	}
	
	TardbaseQueryCol col = parse_sql_col(tdb, toks, index, queryOut);
	if(col.colName) {
		pcalloc(cond);
		cond->oper = TB_QUERY_COND_OPER_Column;
		cond->col = col;
	
		return cond;
	}
	
	return NULL;
}



static TardbaseQueryCond* mk_cond(char oper, TardbaseQueryCond* left, TardbaseQueryCond* right) {
	TardbaseQueryCond* out = pcalloc(out);
	out->oper = oper;
	out->left = left;
	out->right = right;
	return out;
}



static TardbaseQueryCond* parse_query_where_value(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {
	return parse_sql_col_or_value(tdb, toks, index, queryOut);
}


static TardbaseQueryCond* parse_query_where_exp(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut);

static TardbaseQueryCond* parse_query_where_primary(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {
	
	if(CT.type == SQL_TOK_lparen) {
		TardbaseQueryCond* out = parse_query_where_exp(tdb, toks, index, queryOut); 
		
		if(CT.type == SQL_TOK_rparen) {
			panic("missing r-paren in where clause");
		}
		
		return out;
	}
	
	return parse_query_where_value(tdb, toks, index, queryOut);
}


static TardbaseQueryCond* parse_query_where_unary(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {
	
	if(CT.type == SQL_TOK_bang) {
		*index += 1;
		return mk_cond(TB_QUERY_COND_OPER_NOT, parse_query_where_value(tdb, toks, index, queryOut), NULL);
	}
	else if(CT.type == SQL_TOK_minus) {
		*index += 1;
		return mk_cond(TB_QUERY_COND_OPER_neg, parse_query_where_value(tdb, toks, index, queryOut), NULL);
	}
	
	return parse_query_where_primary(tdb, toks, index, queryOut);
}



static TardbaseQueryCond* parse_query_where_factor(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {
	
	TardbaseQueryCond* left = parse_query_where_unary(tdb, toks, index, queryOut);
	while(1) {
		int oper = 0;
		
		switch(CT.type) {
			case SQL_TOK_star: oper = TB_QUERY_COND_OPER_mul; break;
			case SQL_TOK_slash: oper = TB_QUERY_COND_OPER_div; break;
			case SQL_TOK_pct: oper = TB_QUERY_COND_OPER_mod; break;
			default:
				return left; // not an operator
		}
		*index += 1;
		
		TardbaseQueryCond* right = parse_query_where_unary(tdb, toks, index, queryOut);
		if(!right) return left;
		
		left = mk_cond(oper, left, right);
	}
	
	return left;
}



static TardbaseQueryCond* parse_query_where_sum(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {
	
	TardbaseQueryCond* left = parse_query_where_factor(tdb, toks, index, queryOut);
	while(1) {
		int oper = 0;
		
		switch(CT.type) {
			case SQL_TOK_plus: oper = TB_QUERY_COND_OPER_add; break;
			case SQL_TOK_minus: oper = TB_QUERY_COND_OPER_sub; break;
			default:
				return left; // not an operator
		}
		*index += 1;
		
		TardbaseQueryCond* right = parse_query_where_factor(tdb, toks, index, queryOut);
		if(!right) return left;
		
		left = mk_cond(oper, left, right);
	}
	
	return left;
}

static TardbaseQueryCond* parse_query_where_comp(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {
	
	TardbaseQueryCond* left = parse_query_where_sum(tdb, toks, index, queryOut);
	while(1) {
		int oper = 0;
		
		switch(CT.type) {
			case SQL_TOK_eq: oper = TB_QUERY_COND_OPER_eq; break;
			case SQL_TOK_gt: oper = TB_QUERY_COND_OPER_gt; break;
			case SQL_TOK_lt: oper = TB_QUERY_COND_OPER_lt; break;
			default:
				return left; // not an operator
		}
		*index += 1;
		
		TardbaseQueryCond* right = parse_query_where_sum(tdb, toks, index, queryOut);
		if(!right) return left;
		
		left = mk_cond(oper, left, right);
	}
	
	return left;
}



static TardbaseQueryCond* parse_query_where_not(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {

	if(CT.type != SQL_TOK_NOT) {
		return parse_query_where_comp(tdb, toks, index, queryOut);
	}
	*index += 1;
		
	return mk_cond(TB_QUERY_COND_OPER_NOT, parse_query_where_not(tdb, toks, index, queryOut), NULL);
}

static TardbaseQueryCond* parse_query_where_and(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {

	TardbaseQueryCond* left = parse_query_where_not(tdb, toks, index, queryOut);
	while(1) {
		if(CT.type != SQL_TOK_AND) return left;
		
		*index += 1;
		
		TardbaseQueryCond* right = parse_query_where_not(tdb, toks, index, queryOut);
		if(!right) return left;
		
		left = mk_cond(TB_QUERY_COND_OPER_OR, left, right);
	}
	
	return left;
}


static TardbaseQueryCond* parse_query_where_or(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {

	TardbaseQueryCond* left = parse_query_where_and(tdb, toks, index, queryOut);
	while(1) {
		if(CT.type != SQL_TOK_OR) return left;
		
		*index += 1;
		
		TardbaseQueryCond* right = parse_query_where_and(tdb, toks, index, queryOut);
		if(!right) return left;
		
		left = mk_cond(TB_QUERY_COND_OPER_OR, left, right);
	}
	
	return left;
}


// expects "WHERE" to already have been consumed
static TardbaseQueryCond* parse_query_where_exp(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {
	return parse_query_where_or(tdb, toks, index, queryOut);
}



// returns 1 if there should be another column to parse
static int parse_select_column(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {
	
	if(CT.type == SQL_TOK_star) {
		TardbaseQueryCol col = {
			.colName = strdup("*"),
		};	
		*index += 1;
		
		queryOut->hasSelectStar = 1;
		VEC_push(&queryOut->selectCols, col);	
		
		if(CT.type == SQL_TOK_comma) {
			*index += 1;
			return 1;
		}
		
	}
	else if(CT.type == SQL_TOK_ID) {
		
		TardbaseQueryCol col = {
			.colName = strdup(CT.str),
			.outName = strdup(CT.str),
			.outIndex = VEC_len(&queryOut->selectCols),
		};
		
		*index += 1;
		
		if(CT.type == SQL_TOK_dot) {
			*index += 1;
			
			col.tableName = col.colName;
			
			if(CT.type == SQL_TOK_star) {
				col.colName = strdup("*");
				queryOut->hasSelectStar = 1;			
			}
			else if(CT.type != SQL_TOK_ID) {
				panic("expected column name after .");
			}
			else {
				col.colName = strdup(CT.str);
				*index += 1;
			}
		}
		
		VEC_push(&queryOut->selectCols, col);
		
		if(CT.type == SQL_TOK_comma) {
			*index += 1;
			return 1;
		}
	}
	
	return 0;
}



static TardbaseQueryJoin* parse_join_content(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {

	TardbaseQueryJoin* join = pcalloc(join);
	VEC_push(&queryOut->tables, join);
	
	TardbaseTable* subject = TardbaseDB_GetTable(tdb, CT.str);
	if(!subject) {
		panic("unknown table '%s'", CT.str);
	}
	join->tab = subject;
	
	*index += 1;
	if(CT.type == SQL_TOK_ID) {
		join->alias = strdup(CT.str);
		*index += 1;
	}
	else if(CT.type == SQL_TOK_AS) {
		*index += 1;
		if(CT.type == SQL_TOK_ID) {
			join->alias = strdup(CT.str);
			*index += 1;
		}
		else {
			panic("expected table alias after AS");
		}
	}
	
	return join;
}


static void parse_all_joins(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {
	while(1) {
		TardbaseQueryJoin* join = NULL;
	
		if(CT.type != SQL_TOK_JOIN) {
			break;
		}
		
		*index += 1;
		
		if(CT.type != SQL_TOK_ID) {
			panic("expected table name after JOIN")
		}
		
		join = parse_join_content(tdb, toks, index, queryOut);
	
		if(CT.type == SQL_TOK_ON) {
			*index += 1;
			join->on = parse_query_where_exp(tdb, toks, index, queryOut);
		}
	}
}


static void parse_limit_offset(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* query) {

	if(CT.type == SQL_TOK_LIMIT) {
		*index += 1;
		
		if(CT.type != SQL_TOK_Uint) {
			panic("Expected number after LIMIT");
		}
		
		query->limit = CT.uint;
		*index += 1;
	}
	
	if(CT.type == SQL_TOK_OFFSET) {
		*index += 1;
		
		if(CT.type != SQL_TOK_Uint) {
			panic("Expected number after OFFSET");
		}
		
		query->offset = CT.uint;
		*index += 1;
	}
	
}

// expects "SELECT" to already have been consumed
static void parse_select_query(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* query) {
	
	VEC(char*) colNames = {};

	// selected columns
	while(parse_select_column(tdb, toks, index, query));
	
	
	// FROM <table>
	if(CT.type == SQL_TOK_FROM) {
		*index += 1;
		
		if(CT.type != SQL_TOK_ID) {
			panic("expected table name after FROM")
		}
		
		parse_join_content(tdb, toks, index, query);
	}
	
	parse_all_joins(tdb, toks, index, query);
	
	
	/*
	// INTO (create new table)
	parser_context save = *ctx;
	value = parse_string(ctx);
	if(value && !strcasecmp(value, "INTO")) {
		free(value);
	
		consume_whitespace();
		value = parse_string(ctx);
		if(!value || !strlen(value)) {
			panic("no table name given for INTO");
		}
		
		query->intoName = value;
//		query->into = TardbaseDB_GetTable(tdb, value);
//		if(!query->into) {
//			panic("unknown table '%s'", value);
//		}
//		free(value);
	}
	else {
		*ctx = save;
		if(value) free(value);		
	}

*/

	// WHERE
	if(CT.type == SQL_TOK_WHERE) {
		*index += 1;
		query->where = parse_query_where_exp(tdb, toks, index, query);
	}

	parse_limit_offset(tdb, toks, index, query);

	// TODO: order by, group by, etc
}



// expects "UPDATE" to already have been consumed
static void parse_update_query(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* query) {
	

	if(CT.type != SQL_TOK_ID) {
		panic("expected table name after UPDATE")
	}
	
	TardbaseQueryJoin* subject = parse_join_content(tdb, toks, index, query);
	
	parse_all_joins(tdb, toks, index, query);
	

	// SET
	if(CT.type != SQL_TOK_SET) {
		panic("expected SET");
	}
	*index += 1;
	

	// updated columns
	while(1) {
		TardbaseQueryUpdate upd = {};
		
		// column name
		if(CT.type != SQL_TOK_ID) {
			panic("expected column name after SET")
		}
		
		upd.col = parse_sql_col(tdb, toks, index, query);
			
		// the equals sign
		if(CT.type != SQL_TOK_eq) {
			panic("missing = in update query")
		}
		*index += 1;
	
		// the value
		
		upd.immedVal = parse_sql_col_or_value(tdb, toks, index, query);
		if(!upd.immedVal) {
			panic("missing value in update");
		}
		
		VEC_push(&query->updateCols, upd);
		
		// next?
		if(CT.type != SQL_TOK_comma) break;
	};

	// WHERE	
	if(CT.type == SQL_TOK_WHERE) {
		*index += 1;
		query->where = parse_query_where_exp(tdb, toks, index, query);
	}
	
	
	parse_limit_offset(tdb, toks, index, query);
}

// expects "INSERT" to already have been consumed
static void parse_insert_query(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* query) {

	TardbaseQueryJoin* subject;

	// INTO <table>
	if(CT.type == SQL_TOK_INTO) {
		*index += 1;
		
		if(CT.type != SQL_TOK_ID) {
			panic("expected table name after FROM")
		}
		
		subject = parse_join_content(tdb, toks, index, query);
	}


	if(CT.type != SQL_TOK_lparen) {
		panic("expected '(' after INSERT INTO %s", subject->tab->name);
	}
	*index += 1;
	

	// insert columns
	while(1) {	
		if(CT.type != SQL_TOK_ID) {
			panic("invalid column name in insert");
		}
		
			
		VEC_push(&query->selectCols, (TardbaseQueryCol){
			.colName = strdup(CT.str),
			.outIndex = VEC_len(&query->selectCols),
		});
		
		*index += 1;
			
		if(CT.type != SQL_TOK_comma) {
			break;
		}
		*index += 1;
	}
	
	if(CT.type != SQL_TOK_rparen) {
		panic("expected ) after column names in insert statement");
	}
	*index += 1;
	
	
	// VALUES
	if(CT.type != SQL_TOK_VALUES) {
		panic("expected VALUES after column list in insert");
	}
	*index += 1;
	
	u64 rowByteSize = sizeof(TardbaseRow) + sizeof(TardbaseValue) * VEC_len(&query->selectCols);
	

	// values to insert
	while(1) {
		if(CT.type != SQL_TOK_lparen) {
			break; // done
		}
		*index += 1;
		
		TardbaseRow* row = calloc(1, rowByteSize);
		
		for(int i = 0; i < VEC_len(&query->selectCols); i++) {
			// grab the value
			row->vals[i] = parse_sql_value(tdb, toks, index, query);
			
			if(i == VEC_len(&query->selectCols)) {
				panic("too many values")
			}
			
			if(CT.type == SQL_TOK_rparen) {
				*index += 1;
				break;
			}
			if(CT.type == SQL_TOK_comma) {
				*index += 1;
			}
		};


		VEC_push(&query->insertValues, row);
		
		if(CT.type != SQL_TOK_comma) {
			break;
		}
		*index += 1;
	}
}




// expects "DELETE" to already have been consumed
static void parse_delete_query(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* query) {
	
	// FROM <table>
	if(CT.type == SQL_TOK_FROM) {
		*index += 1;
		
		if(CT.type != SQL_TOK_ID) {
			panic("expected table name after FROM")
		}
		
		parse_join_content(tdb, toks, index, query);
	}
	
	parse_all_joins(tdb, toks, index, query);
	
	
	// WHERE
	if(CT.type == SQL_TOK_WHERE) {
		*index += 1;
		query->where = parse_query_where_exp(tdb, toks, index, query);
	}
	
	parse_limit_offset(tdb, toks, index, query);
}




// expects "SHOW" to already have been consumed
static void parse_show_query(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* query) {
	
	// SHOW TABLES
	if(CT.type == SQL_TOK_TABLES) {
		*index += 1;
		query->showTables = 1;
	}
	else if(CT.type == SQL_TOK_COLUMNS) { // SHOW COLUMNS
		*index += 1;
		query->showColumns = 1;
		
		// FROM <table>
		if(CT.type == SQL_TOK_FROM) {
			*index += 1;
			
			if(CT.type != SQL_TOK_ID) {
				panic("expected table name after FROM")
			}
			
			parse_join_content(tdb, toks, index, query);
		}
		
	}
	
	parse_limit_offset(tdb, toks, index, query);	
}








void parse_query_tokens(TardbaseDB* tdb, SQLTokenList* toks, int* index, TardbaseQuery* queryOut) {
	switch(CT.type) {
		case SQL_TOK_SELECT:
			*index += 1;
			queryOut->verb = 's';
			parse_select_query(tdb, toks, index, queryOut);
			
			// big messy mess for resolving select * 
			if(queryOut->hasSelectStar) {
				VEC(TardbaseQueryCol) newSelectCols = {};
				
				VEC_EACHP(&queryOut->selectCols, i, scol) {
					if(!strcmp("*", scol->colName)) {
						// copy every column from the table
						TardbaseQueryJoin* join = TardbaseQuery_GetJoinByName(tdb, queryOut, scol->tableName);
						
						VEC_EACHP(&join->tab->colDefs, i, colDef) {
							TardbaseQueryCol* ncol = VEC_inc(&newSelectCols);
							ncol->inputJoin = join;
							ncol->inputColIndex = colDef->index;
							ncol->outName = sprintfdup("%s.%s", join->alias ? join->alias : join->tab->name, colDef->name);
							ncol->outIndex = VEC_len(&newSelectCols) - 1;
						}
						
					}
					else { // copy over the normal column
						TardbaseQueryCol* ncol = VEC_inc(&newSelectCols);
						ncol->inputJoin = TardbaseQuery_GetJoinByName(tdb, queryOut, scol->tableName);
						
						TardbaseColDef* colDef = TardbaseTable_GetColDef(ncol->inputJoin->tab, scol->colName);
						if(!colDef) {
							panic("invalid column name %s on table %s", scol->colName, ncol->inputJoin->tab->name);
						}
						ncol->inputColIndex = colDef->index;
						ncol->outIndex = VEC_len(&newSelectCols) - 1;
						ncol->outName = strdup(scol->outName);
					}
				
					// clean up the old selectCol struct's internals
					if(scol->tableName) free(scol->tableName);
					if(scol->colName) free(scol->colName);
					if(scol->outName) free(scol->outName);
				}
				
				// swap out the lists
				VEC_free(&queryOut->selectCols);
				memcpy(&queryOut->selectCols, &newSelectCols, sizeof(queryOut->selectCols));
			}
			
			break;
			
		case SQL_TOK_UPDATE:
			*index += 1;
			queryOut->verb = 'u';
			parse_update_query(tdb, toks, index, queryOut);
			break;
		
		case SQL_TOK_INSERT:
			*index += 1;
			queryOut->verb = 'i';
			parse_insert_query(tdb, toks, index, queryOut);
			break;
			
		case SQL_TOK_DELETE:
			*index += 1;
			queryOut->verb = 'd';
			parse_delete_query(tdb, toks, index, queryOut);
			break;
			
		case SQL_TOK_SHOW:
			*index += 1;
			queryOut->verb = 'w';
			parse_show_query(tdb, toks, index, queryOut);
			break;
		
		case SQL_TOK_ALTER:
			*index += 1;
			queryOut->verb = 'a';
//			parse_alter_query(tdb, toks, index, queryOut);
			break;
			
	}
	

	// late binding of column names	
	
	
	VEC_EACHP(&queryOut->selectCols, i, scol) {
		if(scol->inputJoin) continue;
		
		TardbaseQueryJoin* subject = TardbaseQuery_GetJoinByName(tdb, queryOut, scol->tableName);
		scol->inputJoin = subject;
		
		TardbaseColDef* colDef = TardbaseTable_GetColDef(subject->tab, scol->colName);
		if(!colDef) {
			panic("invalid column name %s on table %s", scol->colName, subject->tab->name);
		}
		scol->inputColIndex = colDef->index;
	}
	
	VEC_EACHP(&queryOut->updateCols, i, ucol) {
		TardbaseQueryJoin* subject = TardbaseQuery_GetJoinByName(tdb, queryOut, ucol->col.tableName);
		TardbaseColDef* colDef = TardbaseTable_GetColDef(subject->tab, ucol->col.colName);
		if(!colDef) {
			panic("invalid column name %s on table %s", ucol->col.colName, subject->tab->name);
		}
		
		ucol->col.inputColIndex = colDef->index;
		ucol->col.inputJoin = subject;
	}
	

}


int TardbaseDB_ParseQuery(TardbaseDB* tdb, char* sql, TardbaseQuery* queryOut) {
	
	
	SQLTokenList list = lex_sql(sql); 
	
	int index = 0;
	parse_query_tokens(tdb, &list, &index, queryOut);
	
	
	/*
	parser_context ctx = {};
	ctx.s = sql;
	ctx.curChar = 1;
	ctx.curLine = 1;
	ctx.fileName = "SQL Query";
	
	parse_query_root(&ctx, tdb, queryOut);
	*/
	return 0;
}




//
// save files
//




// expects the value to start on the current char
static TardbaseValue parse_data_value(parser_context* ctx, tb_type_t type) {
	TardbaseValue val = {};
	
	tb_type_t probed = 0;
	char* os = ctx->s;
	bool wasQuoted = 0;
	
	switch(*os) {
	
		case '"':
		case '\'': 
			wasQuoted = 1;
			type = TB_TYPE_String; // forces a string
			break;
		
		case '0': case '1': case '2': case '3': case '4':
		case '5': case '6': case '7': case '8': case '9':
		case '-': case '.': 
			if(strchr(os, ".")) {
				probed = TB_TYPE_Double;
			}
			if(strchr(os, "-")) {
				probed = TB_TYPE_SInt;
			}
			else {
				probed = TB_TYPE_UInt;
			}
			break;
		
		default:
			probed = TB_TYPE_String;
		
	}
		
	
	if(type == TB_TYPE_Invalid) {
		type = probed;
	}

	char* value = parse_string(ctx);
	val.contentType = type; // unless changed by a keyword

	if(!wasQuoted) {
		// check keywords
		if(!strcasecmp(value, "NULL")) {
			val.contentType = TB_TYPE_NULL;
			free(value);
			return val;
		}
		if(!strcasecmp(value, "FALSE")) {
			val.contentType = TB_TYPE_Bool;
			val.uint = 0;
			free(value);
			return val;
		}
		if(!strcasecmp(value, "TRUE")) {
			val.contentType = TB_TYPE_Bool;
			val.uint = 1;
			free(value);
			return val;
		}
	}
	
	switch(type) {
		case TB_TYPE_UInt:
		case TB_TYPE_Date:
		case TB_TYPE_ID:
			val.uint = strtoul(value, NULL, NULL);
			free(value);
			break;
			
		case TB_TYPE_SInt:
			val.sint = strtol(value, NULL, NULL);
			free(value);
			break;
			
		case TB_TYPE_Double:
			val.dbl = strtod(value, NULL);
			free(value);
			break;
			
		case TB_TYPE_String:
			val.str = value;
			break;
			
		default:
			dbg("unhandled value type")
			free(value);
	}
	
	
	return val;
}



// expects the > to be consumed
static void parse_table_descr(parser_context* ctx, TardbaseDB* tdb) {
	char** s = &ctx->s;
	
	int lookingForTableName = 1;
	int lookingForColName = 0;
	int lookingForColType = 0;
	int lookingForSemi = 0;
	
	TardbaseTable* tab = NULL;
	TardbaseColDef* colDef = NULL;
	
	// table name
	consume_whitespace();
	char* value = parse_string(ctx);
	if(HT_get(&tdb->tables, value, &tab)) {
		pcalloc(tab);
		TardbaseTable_Init(tab);
		tab->name = value;
		
		HT_set(&tdb->tables, tab->name, tab);
	}
	else {
		free(value);
	}
	consume_whitespace();
	assert(tab);
	
	// columns
	while(1) {
			
		consume_line_whitespace();
		if(*ctx->s == '\n') { // end
			nextChar();
			break;
		}
	
		// name
		value = parse_string(ctx);
		colDef = TardbaseTable_GetColDef(tab, value);
		if(!colDef) {
			colDef = VEC_inc(&tab->colDefs);
			colDef->name = value;
			colDef->index = VEC_len(&tab->colDefs) - 1;
		}
		else {
			free(value);
		}
		assert(colDef);
		consume_line_whitespace();
				
		// colon
		if(*ctx->s != ':') {
			panic("expected colon in table definition")
		}
		nextChar();
		consume_line_whitespace();
		
		// type
		value = parse_string(ctx);	
					
		tb_type_t type = 0;
		for(int i = 0; i < TB_TYPE__MAX_VALUE; i++) {
			if(!strcasecmp(TB_TYPE__names[i], value)) {
				type = i;
				break;
			}
		}
			
		if(type >= TB_TYPE__MAX_VALUE || !TB_TYPE__validColType[type]) {
			panic("Invalid column type: %s", value);
		}
		else {
			colDef->type = type; 
		}
		free(value);
			
		consume_line_whitespace();
		if(*ctx->s == '\n') { // end
			nextChar();
			break;
		}
		
		if(*ctx->s == ';') { // next column
			nextChar();
			consume_line_whitespace();
			continue;
		}
		
		// maybe a default value	
		if(*ctx->s == '(') {
			nextChar();
			consume_line_whitespace();
			
			colDef->defVal = parse_data_value(ctx, colDef->type);
			
			if(colDef->defVal.contentType == TB_TYPE_Invalid) {
				panic("Invalid default value")
			}
		
		
			consume_line_whitespace();
			if(*ctx->s == ')') {
				nextChar();
			}
			else {
				panic("expected ) after default value");
			}
			consume_line_whitespace();
		}

		consume_line_whitespace();
		if(*ctx->s == '\n') { // end
			nextChar();
			break;
		}
		
		if(*ctx->s == ';') { // next column
			nextChar();
			consume_line_whitespace();
			continue;
		}

	
		break;
	}
	
}





static u64 parse_data_row(parser_context* ctx, TardbaseDB* tdb) {
	char** s = &ctx->s;
	
	int lookingForTableName = 1;
	int lookingForValue = 0;
	int foundID = 0;
	
	TardbaseTable* tab = NULL;
	TardbaseRow* row = NULL;
	
	int colIndex = 0;
	
	
	while(1) {
		switch(**s) {
			case ' ': // whitespace
			case '\t': // whitespace
				nextChar(0);
				break;
			
			
			case '\r': // EOL, validate then return
			case '\n':
				nextChar(0);
				
				if(!foundID) {
					row->id = tab->nextID++;
				}
				
				// TODO: validations	
				return 0;
			
			
			case '@': {
				if(!row) {
					panic("row id found before table name");
				}
			
				nextChar(0);
				char* e = NULL;
				u64 id = strtoul(ctx->s, &e, 10);
				
				ctx->curChar += e - ctx->s;
				ctx->s += e - ctx->s;
				
				if(foundID) {
					dbg("duplicate ide found");
				}
				else {
					row->id = id;
				}
				
				foundID = 1;
				break;
			}
			/*
			case '0': case '1': case '2': case '3': case '4':
			case '5': case '6': case '7': case '8': case '9':
			case '-': {
				if(!lookingForValue) {
					dbg("Stray '%c' name found in wrong place %s:%d:%d", **s, fileName, *curLine, *curChar);
					return o;
				}
				
				char* e = NULL;
				f64 dval = strtod(*s, &e);
				OSetD(o, attrName, dval);
				
				*curChar += e - *s;
				(*s) += e - *s;
				
				lookingForValue = 0;
				break;
			}
			*/
					
			default: {
				if(!(lookingForTableName || lookingForValue)) {
					dbg("Syntax error at %s:%d:%d: '%.10s'", ctx->fileName, ctx->curLine, ctx->curChar, ctx->s);
					nextChar(NULL);
					return tab;
				}
				
				// todo: check for NULL or other special things
				char* value = parse_string(ctx);
				
				if(lookingForTableName) {
					if(HT_get(&tdb->tables, value, &tab)) {
						dbg("Unknown table name: '%s'", value);
						free(value);
						return 0;
					}
					
					
					free(value);
					
					row = calloc(1, sizeof(*row) + sizeof(row->vals[0]) * VEC_len(&tab->colDefs));
					SVEC_push(&tab->rows, row);
					
					
					// TODO: insert ids, bump counters, etc
					// TODO: fill defaults
					
					lookingForTableName = 0;
					lookingForValue = 1;
				}
				else if(lookingForValue) {
					assert(tab);
					
					TardbaseValue* v = &row->vals[colIndex];
					TardbaseColDef* colDef = &VEC_item(&tab->colDefs, colIndex);
					
					v->contentType = colDef->type;
					switch(colDef->type) {
						case TB_TYPE_UInt:
						case TB_TYPE_Date:
						case TB_TYPE_ID:
							v->uint = strtoul(value, NULL, NULL);
							free(value);
							break;
							
						case TB_TYPE_SInt:
							v->sint = strtol(value, NULL, NULL);
							free(value);
							break;
							
						case TB_TYPE_Double:
							v->dbl = strtod(value, NULL);
							free(value);
							break;
							
						case TB_TYPE_String:
							v->str = value;
							break;
							
						default:
							dbg("unhandled value type")
							free(value);
					}
					
					
					colIndex++;
					
					lookingForValue = 1;
				}
				else {
					panic("wut?");
				}
				
				break;
			}
			
		}
	}
	
	
	
	
}



static void parse_root(parser_context* ctx, TardbaseDB* tdb) {
	char** s = &ctx->s;
	
	while(1) {
		switch(**s) { // will always be the first character of a line
			case ' ': // whitespace
			case '\t': // whitespace
			case '\r': // whitespace
			case '\n': // whitespace
				nextChar();
				break;
				
				
			case '#': // comment
				nextChar();
				if(**s == '*') { // multiline
					nextChar();
					while(**s != '*' && **s != '#') {
						if(**s == '\0') return; // unterminated comments are ok
						nextChar();
					}
					nextChar();
					nextChar();
				}
				else { // single
					nextChar();
					while(**s != '\n') {
						if(**s == '\0') return; // unterminated comments are ok
						nextChar();
					}
					nextChar();
				}
				break;
				
				
			case '>': // table definition
				nextChar();
				parse_table_descr(ctx, tdb);
				break;
				
				
			case '=': // data row
				nextChar();
				parse_data_row(ctx, tdb);
				break;

			case '!': // deleted row
				while(**s != '\n') {
					if(**s == '\0') return; // unterminated comments are ok
					nextChar();
				}
				nextChar();
				break;
				
			case 0: // good ending
				return;
				
			default: 
				panic("wut?")
				
		}
	}	

}



void TardbaseDB_ParseFile(TardbaseDB* tdb, char* path) {



	size_t sz;
	char* src = readWholeFileExtra(path, 2, &sz);
	if(!src) return;
	
	src[sz] = '\n';
	src[sz + 1] = '0';
	
	parser_context ctx = {};
	ctx.s = src;
	ctx.curChar = 1;
	ctx.curLine = 1;
	ctx.fileName = path;
	
	parse_root(&ctx, tdb);
	
	free(src);

}

