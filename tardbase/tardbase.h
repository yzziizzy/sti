#ifndef __sti__tardbase_h__
#define __sti__tardbase_h__

#include <stdbool.h>
#include "../sti.h"
#include "../svec.h"


typedef uint8_t u8;
typedef uint16_t u16;
typedef int8_t s8;
typedef uint64_t u64;
typedef int64_t s64;


#define TARDBASE_TYPE_LIST(X) \
	X(Invalid, 0) \
	X(NULL, 0) \
	X(UInt, 1) \
	X(SInt, 1) \
	X(Double, 1) \
	X(String, 1) \
	X(Date, 1) \
	X(ID, 1) \
	X(Bool, 1) \

// color? money? vectors? other random shit?


typedef enum {
	#define X(a, ...) TB_TYPE_##a,
		TARDBASE_TYPE_LIST(X)
	#undef X
		TB_TYPE__MAX_VALUE
} tb_type_t;

extern char const * const TB_TYPE__names[TB_TYPE__MAX_VALUE];
extern u8 const TB_TYPE__validColType[TB_TYPE__MAX_VALUE];


typedef struct TardbaseValue {
	tb_type_t contentType; // NULL, etc
	union {
		char* str;
		double dbl;
		u64 uint;
		s64 sint;
	};
} TardbaseValue;


typedef struct TardbaseRow {
	u64 id;
	u64 createdAt;
	u64 modifiedAt;
	bool deleted;
	TardbaseValue vals[];
} TardbaseRow;



typedef struct TardbaseColDef {
	int index;
	char* name;
	tb_type_t type;
	bool nullable;
	
	TardbaseValue defVal;
} TardbaseColDef;



typedef struct TardbaseTable {
	char* name;
	bool isTemp;
	
	VEC(TardbaseColDef) colDefs;
	
	u64 numRows; // not including deleted rows, which still exist in the rows data structure until vacuumed.
	u64 nextID;
	
	SVEC(TardbaseRow*, 128) rows;
	
} TardbaseTable;


typedef struct SQLToken {
	u16 type;
	union {
		char* str;
		double dbl;
		s64 sint;
		u64 uint;
	};
} SQLToken;


typedef VEC(SQLToken) SQLTokenList;

SQLTokenList lex_sql(char* source);


typedef struct TardbaseDB {
	
	
	HT(TardbaseTable*) tables;
	SLOT(TardbaseTable, 64) tempTables;
	
} TardbaseDB;




void TardbaseValue_Copy(TardbaseValue* dst, TardbaseValue* src);



void TardbaseTable_Init(TardbaseTable* tab);
void TardbaseTable_Destroy(TardbaseTable* tab); 
TardbaseColDef* TardbaseTable_GetColDef(TardbaseTable* tab, char* name);

// Returns the live row, which if edited will be saved. The id is accurate.
TardbaseRow* TardbaseTable_NewRow(TardbaseTable* tab);



void TardbaseRow_Destroy(TardbaseTable* tab, TardbaseRow* row);


void TardbaseDB_Init(TardbaseDB* tdb);
void TardbaseDB_Destroy(TardbaseDB* tdb);
void TardbaseDB_ParseFile(TardbaseDB* tdb, char* path);
void TardbaseDB_WriteFile(TardbaseDB* tdb, char* path);
void TardbaseDB_fPrintTable(TardbaseTable* tab, FILE* f);
TardbaseTable* TardbaseDB_GetTable(TardbaseDB* tdb, char* tableName);


struct TardbaseQueryJoin;
typedef struct TardbaseQueryJoin TardbaseQueryJoin;


// for selects and inserts
typedef struct TardbaseQueryCol {
	// actual values
	TardbaseQueryJoin* inputJoin; // NULL when not resolved
	int inputColIndex; // -1 when not resolved, also used for updates

	// for late binding
	char* tableName; // or table alias
	char* colName;
	
	char* outName; // or "AS" alias
	int outIndex; 
} TardbaseQueryCol;






#define TB_QUERY_COND_OPERATOR_LIST(X) \
	X(Invalid) \
	X(LateBindColumn) \
	X(Column) /* fully resolved and verified */ \
	X(Value) \
	X(eq) \
	X(gt) \
	X(lt) \
	X(gte) \
	X(lte) \
	X(AND) \
	X(OR) \
	X(XOR) \
	X(NOT) \
	X(neg) \
	X(add) \
	X(sub) \
	X(mul) \
	X(div) \
	X(mod) \
	


typedef enum {
	#define X(a, ...) TB_QUERY_COND_OPER_##a,
		TB_QUERY_COND_OPERATOR_LIST(X)
	#undef X
	TB_QUERY_COND_OPER__MAX_VALUE
} tb_query_cond_oper_t;

extern char const * const TB_QUERY_COND_OPER__names[TB_QUERY_COND_OPER__MAX_VALUE];


typedef struct TardbaseQueryCond {
	char oper; // =, >, <, etc
	
	union {
		TardbaseQueryCol col;
		TardbaseValue val; // TB_TYPE_Invalid when it's a column
	};
	
	struct TardbaseQueryCond* left, *right;
} TardbaseQueryCond;

typedef struct TardbaseQueryUpdate {
	// TardbaseTable* dstTab;
//	int dstColIndex;
	TardbaseQueryCol col;
	
	TardbaseQueryCond* immedVal; // possible a column
	
} TardbaseQueryUpdate;


typedef struct TardbaseQueryJoin {
	TardbaseTable* tab;
	char* alias;
	TardbaseQueryCond* on;
	
	TardbaseTable* provokingTable; // upwards on the tree
	s64 cursor;
} TardbaseQueryJoin;


typedef struct TardbaseQuery {
	char verb; // 's'elect, 'u'pdate, 'i'nsert, 'd'elete
	VEC(TardbaseQueryJoin*) tables; // the first one is the subject with no ON conditions, subsequent tables are joins
	
	char* intoName; // for SELECT ... INTO <new table>
	
	VEC(TardbaseQueryCol) selectCols;
	VEC(TardbaseQueryUpdate) updateCols;
	VEC(TardbaseRow*) insertValues; // size and order determined by selectCols

	TardbaseQueryCond* where;
	
	bool showTables;
	bool showColumns;
	bool hasSelectStar;
	
	VEC(TardbaseQueryCond*) lateBoundColumnRefs;
	
	u64 limit;
	u64 offset;

	TardbaseTable* results; // filled when apt 
	
	// execution temps	
	
	
} TardbaseQuery;


TardbaseQueryJoin* TardbaseQuery_GetJoinByName(TardbaseDB* tdb, TardbaseQuery* query, char* nameOrAlias);

TardbaseTable* TardbaseDB_TempTableForQuery(TardbaseDB* tdb, TardbaseQuery* query);
TardbaseTable* TardbaseDB_INTOTableForQuery(TardbaseDB* tdb, char* name, TardbaseQuery* query);

int TardbaseDB_ParseQuery(TardbaseDB* tdb, char* sql, TardbaseQuery* queryOut);

// assume the data structure is valid; GIGO
u64 TardbaseDB_ExecQuery(TardbaseDB* tdb, TardbaseQuery* query);


void TardbaseDB_CleanupQuery(TardbaseDB* tdb, TardbaseQuery* query);



/*



#comment
![deleted row]
>"table name", "column name":type, ...
="table name" "col1 value", ...
?query...


all tables have implicit id, created at, and modified at columns








*/




#define SQL_TOKEN_KEYWORD_LIST(X) \
	X(SELECT) \
	X(FROM) \
	X(AS) \
	X(JOIN) \
	X(LEFT) \
	X(RIGHT) \
	X(FULL) \
	X(INNER) \
	X(OUTER) \
	X(ON) \
	X(WHERE) \
	X(GROUP) \
	X(BY) \
	X(ORDER) \
	X(LIMIT) \
	X(OFFSET) \
	X(ASC) \
	X(DESC) \
	X(INSERT) \
	X(INTO) \
	X(VALUES) \
	X(UPDATE) \
	X(SET) \
	X(REPLACE) \
	X(DELETE) \
	X(SHOW) \
	X(TABLES) \
	X(COLUMNS) \
	X(ALTER) \
	X(TABLE) \
	X(ADD) \
	X(DROP) \
	X(RENAME) \
	X(COLUMN) \
	\
	X(AND) \
	X(OR) \
	X(NOR) \
	X(NAND) \
	X(XOR) \
	X(NOT) \
	\
	X(NULL) \
	X(TRUE) \
	X(FALSE) \


#define SQL_TOKEN_TYPE_LIST(X) \
	X(Invalid) \
	X(EOF) \
	X(String) \
	X(ID) \
	X(Double) \
	X(Uint) \
	X(Sint) \
	X(Bool) \
	\
	X(plus) \
	X(minus) \
	X(star) \
	X(slash) \
	X(pct) \
	X(caret) \
	X(bang) \
	X(comma) \
	X(semi) \
	X(lparen) \
	X(rparen) \
	X(dot) \
	X(eq) \
	X(gt) \
	X(gte) \
	X(lt) \
	X(lte) \
	X(neq) \
	\
	SQL_TOKEN_KEYWORD_LIST(X) \


typedef enum {
	#define X(a, ...) SQL_TOK_##a,
		SQL_TOKEN_TYPE_LIST(X)
	#undef X
	SQL_TOK__MAX_VALUE
} sql_token_t;

extern char const * const SQL_TOK__names[SQL_TOK__MAX_VALUE];




#endif // __sti__tardbase_h__
