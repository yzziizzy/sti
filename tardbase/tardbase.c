#include "tardbase.h"




char const * const TB_TYPE__names[TB_TYPE__MAX_VALUE] = {
	#define X(a, ...) [TB_TYPE_##a] = #a,
		TARDBASE_TYPE_LIST(X)
	#undef X
};

u8 const TB_TYPE__validColType[TB_TYPE__MAX_VALUE] = {
	#define X(a, b) [TB_TYPE_##a] = b,
		TARDBASE_TYPE_LIST(X)
	#undef X
};

char const * const TB_QUERY_COND_OPER__names[TB_QUERY_COND_OPER__MAX_VALUE] = {
	#define X(a, ...) [TB_QUERY_COND_OPER_##a] = #a,
		TB_QUERY_COND_OPERATOR_LIST(X)
	#undef X
};



static bool is_unquoted_safe(char* s) {
	return strlen(s) == strspn(s, "abcdefghijklmnopqrstuvwxyz_ABCDEFGHIJKLMNOPQRSTUVWXYZ-0123456789.");
}




void TardbaseDB_Init(TardbaseDB* tdb) {
	HT_init(&tdb->tables, 64);
}

void TardbaseDB_Destroy(TardbaseDB* tdb) {
	
	HT_EACH(&tdb->tables, name, TardbaseTable*, tab) {
		TardbaseTable_Destroy(tab);
		free(tab);
	}
	
	HT_destroy(&tdb->tables);
}


void TardbaseTable_Init(TardbaseTable* tab) {
	tab->nextID = 1;
}

void TardbaseTable_Destroy(TardbaseTable* tab) {
	SVEC_EACHP(&tab->rows, i, rowp) {
		TardbaseRow_Destroy(tab, *rowp);
		free(*rowp);
	}
	
	SVEC_free(&tab->rows);
	
	free(tab->name);
	
	VEC_EACHP(&tab->colDefs, i, col) {
		free(col->name);
	}
	VEC_free(&tab->colDefs);
}



void TardbaseRow_Destroy(TardbaseTable* tab, TardbaseRow* row) {
	
	VEC_EACHP(&tab->colDefs, i, col) {
		TardbaseValue* val = &row->vals[i];
		
		if(val->contentType == TB_TYPE_String) {
			free(val->str);
		}
	}
}




TardbaseColDef* TardbaseTable_GetColDef(TardbaseTable* tab, char* name) {
	VEC_EACHP(&tab->colDefs, i, col) {
		if(!strcmp(col->name, name)) return col;
	}
	
	return NULL;
}




void TardbaseValue_fPrint(TardbaseValue* val, FILE* f) {
	switch(val->contentType) {
		case TB_TYPE_String:
			if(val->str) {
				fputc('"', f);
				for(long j = 0; val->str[j]; j++) {
					u8 c = val->str[j]; 
					
					if(c <= '~' && c >= ']') fputc(c, f);
					else if(c >= '#' && c <= ']') fputc(c, f);
					else if(c == ' ' || c == '!') fputc(c, f);
					else if(c == '\t') fprintf(f, "\\t");
					else if(c == '\r') fprintf(f, "\\r");
					else if(c == '\n') fprintf(f, "\\n");
					else if(c == '\0') fprintf(f, "\\0");
					else if(c == '"') fprintf(f, "\\\"");
					else /*if(c >= 0x7f || c <= 0x1f)*/ fprintf(f, "\\%.2X", c);
				}
				fputc('"', f);
			}
			else fprintf(f, "\"\"");
			break;
		
		case TB_TYPE_SInt: fprintf(f, "%ld", val->sint); break;
		case TB_TYPE_UInt: fprintf(f, "%lu", val->uint); break;
		case TB_TYPE_Double: fprintf(f, "%f", val->dbl); break;
		default:
			panic("unhandled column type");
	}
}



void TardbaseDB_WriteFile(TardbaseDB* tdb, char* path) {
	
	FILE* f = fopen(path, "w");
	
	fprintf(f, "\n");
	
	HT_EACH(&tdb->tables, name, TardbaseTable*, tab) {
		fprintf(f, is_unquoted_safe(name) ? ">%s " : ">\"%s\" ", name);
		
		VEC_EACHP(&tab->colDefs, i, col) {
			fprintf(f, is_unquoted_safe(col->name) ? "%s:%s" : "\"%s\":%s", col->name, TB_TYPE__names[col->type]);
			if(col->defVal.contentType != TB_TYPE_Invalid) {
				fputc('(', f);
				TardbaseValue_fPrint(&col->defVal, f);
				fputc(')', f);
			}
			fprintf(f, "; ");
		}
		
		fprintf(f, "\n");
	}
	
	
	fprintf(f, "\n");

	HT_EACH(&tdb->tables, name, TardbaseTable*, tab) {
		SVEC_EACHP(&tab->rows, i, rowp) {
			TardbaseRow* row = *rowp;
			
			char sigil = row->deleted ? '!' : '=';
			
			fprintf(f, is_unquoted_safe(tab->name) ? "%c%s " : "%c\"%s\" ", sigil, tab->name);
			fprintf(f, "@%lu ", row->id);
			
			VEC_EACHP(&tab->colDefs, i, col) {
				TardbaseValue_fPrint(&row->vals[i], f);
				fputc(' ', f);
			}
			
			fprintf(f, "\n");
		}
		
		fprintf(f, "\n");
	}		
}


void TardbaseDB_fPrintTable(TardbaseTable* tab, FILE* f) {
	fprintf(f, ">\"%s\" ", tab->name);
	
	VEC_EACHP(&tab->colDefs, i, col) {
		fprintf(f, is_unquoted_safe(col->name) ? "%s:%s" : "\"%s\":%s", col->name, TB_TYPE__names[col->type]);
		if(col->defVal.contentType != TB_TYPE_Invalid) {
			fputc('(', f);
			TardbaseValue_fPrint(&col->defVal, f);
			fputc(')', f);
		}
		fprintf(f, "; ");
	}
	
	fprintf(f, "\n");
	
	SVEC_EACHP(&tab->rows, i, rowp) {
		TardbaseRow* row = *rowp;
		
		char sigil = row->deleted ? '!' : '=';
		
		fprintf(f, is_unquoted_safe(tab->name) ? "%c%s " : "%c\"%s\" ", sigil, tab->name);
		fprintf(f, "@%lu ", row->id);
		
		VEC_EACHP(&tab->colDefs, i, col) {
			TardbaseValue_fPrint(&row->vals[i], f);
			fputc(' ', f);
		}
		
		fprintf(f, "\n");
	}

}

TardbaseTable* TardbaseDB_GetTable(TardbaseDB* tdb, char* tableName) {
	TardbaseTable* tab = NULL;
	HT_get(&tdb->tables, tableName, &tab);
	return tab;
}


// Returns the live row, which if edited will be saved. The id is accurate.
TardbaseRow* TardbaseTable_NewRow(TardbaseTable* tab) {
	TardbaseRow* row = calloc(1, sizeof(*row) + sizeof(row->vals[0]) * VEC_len(&tab->colDefs));
	SVEC_push(&tab->rows, row);
	row->id = tab->nextID++;
		
	return row;
}


void TardbaseTable_FillRowDefaults(TardbaseTable* tab, TardbaseRow* row) {
	VEC_EACHP(&tab->colDefs, i, colDef) {
		TardbaseValue_Copy(&row->vals[i], &colDef->defVal);	
	}
}





//
// Queries
//

TardbaseTable* TardbaseDB_TempTableForQuery(TardbaseDB* tdb, TardbaseQuery* query) {
	
	TardbaseTable* tab = SLOT_inc(&tdb->tempTables);
	tab->name = strdup("#-query temp-");
	tab->isTemp = 1;
	
	VEC_EACHP(&query->selectCols, i, scol) {
		TardbaseColDef* colDef = VEC_inc(&tab->colDefs);
		colDef->name = strdup(scol->outName);
		colDef->index = VEC_len(&tab->colDefs) - 1;
		colDef->type = VEC_item(&scol->inputJoin->tab->colDefs, scol->inputColIndex).type;
	}
	
	return tab;
}

TardbaseTable* TardbaseDB_INTOTableForQuery(TardbaseDB* tdb, char* name, TardbaseQuery* query) {
	
	TardbaseTable* tab = pcalloc(tab);
	tab->name = strdup(name);
	HT_set(&tdb->tables, tab->name, tab);
	
	VEC_EACHP(&query->selectCols, i, scol) {
		TardbaseColDef* colDef = VEC_inc(&tab->colDefs);
		colDef->name = strdup(scol->outName);
		colDef->index = VEC_len(&tab->colDefs) - 1;
		colDef->type = VEC_item(&scol->inputJoin->tab->colDefs, scol->inputColIndex).type;
	}
	
	return tab;
}

void TardbaseValue_Copy(TardbaseValue* dst, TardbaseValue* src) {
	
	if(dst->contentType == TB_TYPE_String) free(dst->str);
	
	dst->contentType = src->contentType;
	
	switch(src->contentType) {
		case TB_TYPE_String:
			dst->str = strdup(src->str);
			break;
			
		case TB_TYPE_SInt:
		case TB_TYPE_UInt:
		case TB_TYPE_Double:
			dst->uint = src->uint;
			break;
		
		default:
			panic("unhandled data type");
	}
}


TardbaseValue TardbaseValue_Coerce(TardbaseValue* val, tb_type_t type) {
	TardbaseValue out = {};
	out.contentType = type;
	
	switch(val->contentType) {
		case TB_TYPE_String:
			switch(type) {
				case TB_TYPE_String: out.str = strdup(val->str); return out;
				case TB_TYPE_SInt: out.sint = strtol(val->str, NULL, 0); return out;
				case TB_TYPE_UInt: out.uint = strtoul(val->str, NULL, 0); return out;
				case TB_TYPE_Double: out.dbl = strtod(val->str, NULL); return out;
			}
			panic("unhandled type");
			
		case TB_TYPE_SInt:
			switch(type) {
				case TB_TYPE_String: out.str = sprintfdup("%ld", val->sint); return out;
				case TB_TYPE_SInt: out.sint = val->sint; return out;
				case TB_TYPE_UInt: out.uint = val->sint; return out;
				case TB_TYPE_Double: out.dbl = val->sint; return out;
			}
			panic("unhandled type");
			
		case TB_TYPE_UInt:
			switch(type) {
				case TB_TYPE_String: out.str = sprintfdup("%lu", val->uint); return out;
				case TB_TYPE_SInt: out.sint = val->uint; return out;
				case TB_TYPE_UInt: out.uint = val->uint; return out;
				case TB_TYPE_Double: out.dbl = val->uint; return out;
			}
			panic("unhandled type");
			
		case TB_TYPE_Double:
			switch(type) {
				case TB_TYPE_String: out.str = sprintfdup("%f", val->dbl); return out;
				case TB_TYPE_SInt: out.sint = val->dbl; return out;
				case TB_TYPE_UInt: out.uint = val->dbl; return out;
				case TB_TYPE_Double: out.dbl = val->dbl; return out;
			}
			panic("unhandled type");
			
		default:
			panic("unhandled type");
	}
	
	return out;
}

static TardbaseValue TardbaseDB_GetQueryColumnValue(TardbaseDB* tdb, TardbaseQuery* query, TardbaseQueryCol* col) {
	
	if(!col->inputJoin) {
		panic("no such table %s", col->tableName);
	}
	
	assert(col->inputJoin->cursor >= 0);
	TardbaseRow* row = SVEC_item(&col->inputJoin->tab->rows, col->inputJoin->cursor);
	
	return row->vals[col->inputColIndex]; // frees, leaks, something. strings are a bitch
}



static TardbaseValue eval_where(TardbaseDB* tdb, TardbaseQuery* query, TardbaseQueryCond* wh) {
	TardbaseValue left = {};
	TardbaseValue right = {};

	bool ret = 0;

	switch(wh->oper) {
		case TB_QUERY_COND_OPER_Value:
			return wh->val;
			
		case TB_QUERY_COND_OPER_Column:
			return TardbaseDB_GetQueryColumnValue(tdb, query, &wh->col);
		
		case TB_QUERY_COND_OPER_eq:
			left = eval_where(tdb, query, wh->left);
			right = eval_where(tdb, query, wh->right);
			
			if(left.contentType == TB_TYPE_String && right.contentType != TB_TYPE_String) return (TardbaseValue){.contentType = TB_TYPE_UInt, .uint = 0};
			if(right.contentType == TB_TYPE_String && left.contentType != TB_TYPE_String) return (TardbaseValue){.contentType = TB_TYPE_UInt, .uint = 0};
			
//			dbg("%s = %s", TB_TYPE__names[left.contentType], TB_TYPE__names[right.contentType])
			
			switch(left.contentType) {
				case TB_TYPE_String:
					ret = !strcasecmp(left.str, right.str);
					break;
					
				case TB_TYPE_SInt:
					switch(right.contentType) {
						case TB_TYPE_SInt: ret = left.sint == right.sint; break;
						case TB_TYPE_UInt: ret = left.sint == right.uint; break;
						case TB_TYPE_Double: ret = left.sint == (s64)right.dbl; break;
					}
					break;
					
				case TB_TYPE_UInt:
					switch(right.contentType) {
						case TB_TYPE_SInt: ret = left.uint == right.sint; break;
						case TB_TYPE_UInt: ret = left.uint == right.uint; break;
						case TB_TYPE_Double: ret = left.uint == (u64)right.dbl; break;
					}
					break;
					
				case TB_TYPE_Double:
					switch(right.contentType) {
						case TB_TYPE_SInt: ret = (s64)left.dbl == right.sint; break;
						case TB_TYPE_UInt: ret = (u64)left.dbl == right.uint; break;
						case TB_TYPE_Double: ret = left.dbl == right.dbl; break;
					}
					break;
			}
			return (TardbaseValue){.contentType = TB_TYPE_Bool, .uint = ret};
			
		case TB_QUERY_COND_OPER_AND:
			left = eval_where(tdb, query, wh->left);
			right = eval_where(tdb, query, wh->right);
			ret = left.uint && right.uint;
			break;
			
		case TB_QUERY_COND_OPER_OR:
			// TODO: coerce to bool
			left = eval_where(tdb, query, wh->left);
			right = eval_where(tdb, query, wh->right);
			ret = left.uint || right.uint;
			break;
			
		case TB_QUERY_COND_OPER_NOT:
			left = eval_where(tdb, query, wh->left);
			ret = !left.uint;
			break;
		
		case TB_QUERY_COND_OPER_add:
			left = eval_where(tdb, query, wh->left);
			right = eval_where(tdb, query, wh->right);
			switch(left.contentType) {
				case TB_TYPE_SInt:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .sint = left.sint + right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .sint = left.sint + right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = (double)left.sint + right.dbl};
					}
					break;
					
				case TB_TYPE_UInt:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .uint = left.sint + right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_UInt, .uint = left.sint + right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = (double)left.uint + right.dbl};
					}
					break;
					
				case TB_TYPE_Double:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = left.dbl + (double)right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = left.dbl + (double)right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = left.dbl + right.dbl};
					}
					break;
			}			
			return (TardbaseValue){.contentType = TB_TYPE_NULL};
		
		case TB_QUERY_COND_OPER_sub:
			left = eval_where(tdb, query, wh->left);
			right = eval_where(tdb, query, wh->right);
			switch(left.contentType) {
				case TB_TYPE_SInt:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .sint = left.sint - right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .sint = left.sint - right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = (double)left.sint - right.dbl};
					}
					break;
					
				case TB_TYPE_UInt:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .uint = left.sint - right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_UInt, .uint = left.sint - right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = (double)left.uint - right.dbl};
					}
					break;
					
				case TB_TYPE_Double:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = left.dbl - (double)right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = left.dbl - (double)right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = left.dbl - right.dbl};
					}
					break;
			}			
			return (TardbaseValue){.contentType = TB_TYPE_NULL};
			
		case TB_QUERY_COND_OPER_mul:
			left = eval_where(tdb, query, wh->left);
			right = eval_where(tdb, query, wh->right);
			switch(left.contentType) {
				case TB_TYPE_SInt:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .sint = left.sint * right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .sint = left.sint * right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = (double)left.sint * right.dbl};
					}
					break;
					
				case TB_TYPE_UInt:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .uint = left.sint * right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_UInt, .uint = left.sint * right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = (double)left.uint * right.dbl};
					}
					break;
					
				case TB_TYPE_Double:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = left.dbl * (double)right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = left.dbl * (double)right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = left.dbl * right.dbl};
					}
					break;
			}			
			return (TardbaseValue){.contentType = TB_TYPE_NULL};
			
		case TB_QUERY_COND_OPER_div:
			left = eval_where(tdb, query, wh->left);
			right = eval_where(tdb, query, wh->right);
			switch(left.contentType) {
				case TB_TYPE_SInt:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .sint = left.sint / right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .sint = left.sint / right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = (double)left.sint / right.dbl};
					}
					break;
					
				case TB_TYPE_UInt:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .uint = left.sint / right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_UInt, .uint = left.sint / right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = (double)left.uint / right.dbl};
					}
					break;
					
				case TB_TYPE_Double:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = left.dbl / (double)right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = left.dbl / (double)right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = left.dbl / right.dbl};
					}
					break;
			}			
			return (TardbaseValue){.contentType = TB_TYPE_NULL};
			
		case TB_QUERY_COND_OPER_mod:
			left = eval_where(tdb, query, wh->left);
			right = eval_where(tdb, query, wh->right);
			switch(left.contentType) {
				case TB_TYPE_SInt:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .sint = left.sint % right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .sint = left.sint % right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = fmod((double)left.sint, right.dbl)};
					}
					break;
					
				case TB_TYPE_UInt:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_SInt, .uint = left.sint % right.sint};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_UInt, .uint = left.sint % right.uint};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = fmod((double)left.uint, right.dbl)};
					}
					break;
					
				case TB_TYPE_Double:
					switch(right.contentType) {
						case TB_TYPE_SInt: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = fmod(left.dbl, (double)right.sint)};
						case TB_TYPE_UInt: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = fmod(left.dbl, (double)right.uint)};
						case TB_TYPE_Double: return (TardbaseValue){.contentType = TB_TYPE_Double, .dbl = fmod(left.dbl, right.dbl)};
					}
					break;
			}			
			return (TardbaseValue){.contentType = TB_TYPE_NULL};
			
			
		default:
			panic("unhandled operator")
			
	}
	
	return (TardbaseValue){.contentType = TB_TYPE_Bool, .uint = ret};
}


static bool check_where(TardbaseDB* tdb, TardbaseQuery* query, TardbaseQueryCond* wh) {
	if(!wh) return 1;
	
	TardbaseValue res = eval_where(tdb, query, wh);
	
	return res.uint;
} 



TardbaseValue TardbaseQuery_ResolveCond(TardbaseDB* db, TardbaseQuery* query, TardbaseQueryCond* cond, tb_type_t coerceType) {
	
	TardbaseValue res = eval_where(db, query, cond);
	
	if(coerceType != TB_TYPE_Invalid && res.contentType != TB_TYPE_Invalid) {
		res = TardbaseValue_Coerce(&res, coerceType);
	}
	
	return res;
}


// returns 0 if the next row was loaded,
//         1 if the cursor overflowed and the parent table should be incremented, the child was left "unstarted"
static int next_row(TardbaseDB* db, TardbaseQuery* query, int i) {
	if(i < 0) {
		panic("wut?");
	}
	if(i >= VEC_len(&query->tables)) panic("wut?");
	
	TardbaseQueryJoin* join = VEC_item(&query->tables, i);
	
	
	
	// unstarted tables
	if(join->cursor == -1) {
		if(SVEC_len(&join->tab->rows) == 0) { // zero-row table, just pass-through
			if(i == VEC_len(&query->tables) - 1) return 0; // the row doesn't exist, but it's as "loaded" as it will ever be
			return next_row(db, query, i + 1); // pass through to the next join
		}
		else {
			join->cursor = 0; // start the table. it has at least one row
//			dbg("starting table %s", join->tab->name);
		
			// recurse to start the next one, which ostensibly should be unstarted too.
			if(i == VEC_len(&query->tables) - 1) return 0; // the row doesn't exist, but it's as "loaded" as it will ever be
			return next_row(db, query, i + 1);
		}
	}
	
	// tables already going. all tables here have rows
	int res; 
	if(i == VEC_len(&query->tables) - 1) { // last table
		join->cursor++; // increment the row, then check if we overflowed 
		
		if(join->cursor >= SVEC_len(&join->tab->rows)) { // overflow, reset table and return 1
//			dbg("reached end of %s table", join->tab->name);
			
			join->cursor = -1;
			return 1;
		}
		
		return 0;
	}
	else { // not the last table, poke the next one before incrementing here
		res = next_row(db, query, i + 1);
		if(res == 0) return 0; // new row loaded downstream, no need to increment here.
		if(res == 1) {
			// downstream overflowed. increment row here then poke the next one
			join->cursor++;
			
			if(join->cursor >= SVEC_len(&join->tab->rows)) { // overflow, reset table and return 1
//				dbg("reached end of %s table", join->tab->name);
				
				join->cursor = -1;
				return 1;
			}
			
			// poke the subsequent tables which should be in reset state.
			return next_row(db, query, i + 1); // BUG: should this be checked and looped on?
		}
		
		panic("wut?")
		return 2;
	}
}



int TardbaseDB_NextQueryRow(TardbaseDB* db, TardbaseQuery* query) {
	
	while(1) {
		if(next_row(db, query, 0)) {
//			dbg("query scan ended")
			return 1;
		}
	
		bool good = 1; 
		VEC_EACH(&query->tables, i, join) {
			if(SVEC_item(&join->tab->rows, join->cursor)->deleted) {
				good = 0;
				break;
			}
			
			if(join->on) {
				if(!check_where(db, query, join->on)) {
					good = 0;
					break;
				}
			}
		}
		
		if(good) return 0;
	}
	
	
	return 0;
}

int TardbaseDB_StartQueryScan(TardbaseDB* db, TardbaseQuery* query) {
	
	VEC_EACH(&query->tables, i, join) {
		join->cursor = -1; // -1 means the table is starting
	}
	
	return 0;// TardbaseDB_NextQueryRow(db, query);
}



static TardbaseTable* get_subject(TardbaseDB* db, TardbaseQuery* q) {
	if(VEC_len(&q->tables) == 0) return NULL;
	return VEC_item(&q->tables, 0)->tab;
}

TardbaseQueryJoin* TardbaseQuery_GetJoinByName(TardbaseDB* tdb, TardbaseQuery* query, char* nameOrAlias) {
	
	if(nameOrAlias == NULL || strlen(nameOrAlias) == 0) {
		if(VEC_len(&query->tables)) return VEC_head(&query->tables);
		return NULL;
	}
	
	VEC_EACH(&query->tables, i, join) {
		if(!strcasecmp(join->tab->name, nameOrAlias)) return join;
	}
	VEC_EACH(&query->tables, i, join) {
		if(!strcasecmp(join->alias, nameOrAlias)) return join;
	}
	
	return NULL;
}



// this is wrong, because the same table can join multiple times. the col needs to specify the join, not the table
TardbaseValue* TardbaseQuery_GetCursorRowCol(TardbaseDB* tdb, TardbaseQuery* query, TardbaseQueryJoin* join, int colIndex) {
	
	assert(join->cursor >= 0);
	TardbaseRow* row = SVEC_item(&join->tab->rows, join->cursor);
	
	return &row->vals[colIndex]; // frees, leaks, something. strings are a bitch
}


u64 TardbaseDB_ExecQuery(TardbaseDB* tdb, TardbaseQuery* query) {
	TardbaseTable* subject = get_subject(tdb, query);
	
	int limit = 0;
	
	switch(query->verb) {
		case 's': // SELECT
			assert(subject);
			u64 matches = 0;
			
			TardbaseTable* outTab;
			if(query->intoName) {
				outTab = TardbaseDB_INTOTableForQuery(tdb, query->intoName, query);
			}
			else {
				outTab = TardbaseDB_TempTableForQuery(tdb, query);
			}
			
			
			TardbaseDB_StartQueryScan(tdb, query);
			while(!TardbaseDB_NextQueryRow(tdb, query)) {
				
				bool failed = !check_where(tdb, query, query->where);
				if(failed) continue;
				
				matches++;
				if(matches < query->offset + 1) continue;
				
				TardbaseRow* outRow = TardbaseTable_NewRow(outTab);
				VEC_EACHP(&query->selectCols, i, scol) {
					TardbaseValue* v = TardbaseQuery_GetCursorRowCol(tdb, query, scol->inputJoin, scol->inputColIndex);
					TardbaseValue_Copy(&outRow->vals[i], v);
				}
				
				limit++;
				if(query->limit && limit >= query->limit) {
					break;
				}
			}
			
			query->results = outTab;
			
			return matches;
		
		case 'u': // UPDATE
			assert(subject);
			u64 updates = 0;
			
			TardbaseDB_StartQueryScan(tdb, query);
			while(!TardbaseDB_NextQueryRow(tdb, query)) {
			
//				if(row->deleted) continue;
				
//				VEC_head(&query->tables)->cursor = i;
				
				bool failed = !check_where(tdb, query, query->where);
				if(failed) continue;
				
				updates++;
				if(updates < query->offset + 1) continue;
				
				VEC_EACHP(&query->updateCols, i, ucol) {
					TardbaseColDef* colDef = &VEC_item(&ucol->col.inputJoin->tab->colDefs, ucol->col.inputColIndex);
					TardbaseValue tmp = TardbaseQuery_ResolveCond(tdb, query, ucol->immedVal, colDef->type);
					
					TardbaseValue* v = TardbaseQuery_GetCursorRowCol(tdb, query, ucol->col.inputJoin, ucol->col.inputColIndex);
//					tmp = TardbaseValue_Coerce(&ucol->immedVal, colDef->type); 					
					TardbaseValue_Copy(v, &tmp);
					
					
					
					
					if(tmp.contentType == TB_TYPE_String) free(tmp.str);
				}
				
				limit++;
				if(query->limit && limit >= query->limit) {
					break;
				}
			}
			
			return updates;
		
		case 'i': // INSERT
			assert(subject);
			u64 inserts = 0;
			
			VEC_EACH(&query->insertValues, i, rawRow) {
				
				TardbaseRow* insRow = TardbaseTable_NewRow(subject);
				TardbaseTable_FillRowDefaults(subject, insRow);
				
				inserts++;
				
				VEC_EACHP(&query->selectCols, j, scol) {
					TardbaseColDef* colDef = &VEC_item(&subject->colDefs, scol->inputColIndex);
					TardbaseValue tmp = TardbaseValue_Coerce(&rawRow->vals[j], colDef->type); 
				
				
					TardbaseValue_Copy(&insRow->vals[scol->inputColIndex], &tmp);
					
					if(tmp.contentType == TB_TYPE_String) free(tmp.str);
				}
			}
			
			return inserts;
		
		case 'd': // DELETE
			assert(subject);
			u64 deletes = 0;
			
			TardbaseDB_StartQueryScan(tdb, query);
			while(!TardbaseDB_NextQueryRow(tdb, query)) {
				
				bool failed = !check_where(tdb, query, query->where);
				if(failed) continue;
				
				deletes++;
				if(deletes < query->offset + 1) continue;
				
				SVEC_item(&subject->rows, VEC_head(&query->tables)->cursor)->deleted = 1;
			
				limit++;
				if(query->limit && limit >= query->limit) {
					break;
				}
			}
			
			return deletes;
			
		case 'w': // SHOW
			if(query->showTables) {
			
				TardbaseTable* outTab = SLOT_inc(&tdb->tempTables);
				outTab->name = strdup("#-query temp-");
				outTab->isTemp = 1;
				
				TardbaseColDef* colDef;
				colDef = VEC_inc(&outTab->colDefs);
				colDef->name = strdup("table_name");
				colDef->index = VEC_len(&outTab->colDefs) - 1;
				colDef->type = TB_TYPE_String;
				
				HT_EACH(&tdb->tables, name, TardbaseTable*, tab) {
					TardbaseRow* row = TardbaseTable_NewRow(outTab);
					row->vals[0].contentType = TB_TYPE_String;
					row->vals[0].str = strdup(tab->name);
				}
				
				query->results = outTab;
			}
			else if(query->showColumns) {
			
				TardbaseTable* outTab = SLOT_inc(&tdb->tempTables);
				outTab->name = strdup("#-query temp-");
				outTab->isTemp = 1;
				
				TardbaseColDef* colDef;
				colDef = VEC_inc(&outTab->colDefs);
				colDef->name = strdup("table_name");
				colDef->index = VEC_len(&outTab->colDefs) - 1;
				colDef->type = TB_TYPE_String;
				
				colDef = VEC_inc(&outTab->colDefs);
				colDef->name = strdup("column_name");
				colDef->index = VEC_len(&outTab->colDefs) - 1;
				colDef->type = TB_TYPE_String;
				
				colDef = VEC_inc(&outTab->colDefs);
				colDef->name = strdup("column_type");
				colDef->index = VEC_len(&outTab->colDefs) - 1;
				colDef->type = TB_TYPE_String;
			
				if(subject) {
					VEC_EACHP(&subject->colDefs, i, cd) {
						TardbaseRow* row = TardbaseTable_NewRow(outTab);
						row->vals[0].contentType = TB_TYPE_String;
						row->vals[0].str = strdup(subject->name);
						row->vals[1].contentType = TB_TYPE_String;
						row->vals[1].str = strdup(cd->name);
						row->vals[2].contentType = TB_TYPE_String;
						row->vals[2].str = strdup(TB_TYPE__names[cd->type]);
					}
				}
				else {
					HT_EACH(&tdb->tables, name, TardbaseTable*, tab) {
						VEC_EACHP(&tab->colDefs, i, cd) {
							TardbaseRow* row = TardbaseTable_NewRow(outTab);
							row->vals[0].contentType = TB_TYPE_String;
							row->vals[0].str = strdup(tab->name);
							row->vals[1].contentType = TB_TYPE_String;
							row->vals[1].str = strdup(cd->name);
							row->vals[2].contentType = TB_TYPE_String;
							row->vals[2].str = strdup(TB_TYPE__names[cd->type]);
						}
					}
				}
				
				query->results = outTab;
			}
		
			return 0;
	}
	
	return 0;
}


void TardbaseDB_CleanupQuery(TardbaseDB* tdb, TardbaseQuery* query) {
	
	if(query->results && query->results->isTemp) {
		TardbaseTable_Destroy(query->results);
		SLOT_rm(&tdb->tempTables, query->results);
		query->results = NULL;
	}
	
	// TODO: the various vectors
	// TODO: recursively free the where conditions
}


