// Данните, които връща сървърът (вж. server/src/apiserver.cpp).

export interface Me {
  email: string
  name: string
  role: 'student' | 'librarian'
  profileComplete: boolean
}

export interface AuthConfig {
  googleClientId: string
  domain: string
  devLogin: boolean
  fakeAi: boolean // пробен сървър с измислен ИИ (--ai-url)
}

export interface ProfileField {
  id: number
  label: string
  kind: 'text' | 'number' | 'choice' | 'phone' | 'date'
  options: string[]
  required: boolean
}

export interface Category {
  id: number
  name: string
}

export interface Edition {
  id: number
  title: string
  author: string
  categoryId: number
  category: string
  year: number
  isbn: string
  publisher: string
  language: string
  description: string
  format: string
  formatName: string
  size: number
  readable: boolean
  file: string // отпечатък на файла - познава се, ако книгата е сменена
  progress?: string
}

// Кратко резюме на книга от ИИ (вж. server/src/booksummary.h).
export interface Summary {
  text: string
  sources: { name: string; url: string }[] // празен url = описанието в каталога
  model: string
  shared: boolean // false = направено по първите страници, вижда го само този студент
}

// Отметка; position = номер на страница (като текст).
export interface Bookmark {
  position: string
  note: string
  createdAt: string
}

export interface Resource {
  id: number
  name: string
  url: string
  description: string
  searchUrl: string // адрес с {q}; празно = копираме заявката и отваряме базата
  live: SourceKey // сървърът търси в нея на живо; празно = само връзка
}

// „Питай библиотеката“ (вж. src/inquiries.h в основния проект).
export interface QuestionMessage {
  id: number
  fromLibrary: boolean
  text: string
  date: string // само дата, без час
}
export interface Question {
  id: number
  anonymous: boolean
  about: string // за коя книга или статия е; може да е празно
  waiting: boolean // чака отговор от библиотеката
  unread: boolean // има отговор, който студентът още не е видял
  messages: QuestionMessage[] // поне едно
}
// Какво вижда библиотеката, когато въпросът е с име.
export interface Identity {
  name: string
  faculty: string
}

// База, в която сървърът търси на живо (вж. server/src/databasesearch.h).
export type SourceKey = string // 'openalex', 'scopus', 'wos', 'proquest', 'pubmed'
export interface SearchSource {
  key: SourceKey
  name: string
  ready: boolean // false = библиотеката още не е сложила ключ за нея
  filters: string[] // 'type', 'year', 'lang', 'field', 'oa', 'uni', 'cited'
  types: string[] // видовете публикации, които различава
}

// Публикация, намерена в някоя от базите (вж. server/src/literaturesource.h).
export interface FoundWork {
  id: string
  title: string
  authors: string[]
  moreAuthors: boolean
  firstAuthorOnly: boolean // Scopus дава само първия автор
  year: number
  venue: string
  type: string
  language: string
  doi: string
  citedBy: number
  openAccess: boolean
  fullTextUrl: string
  abstract: string
  url: string // записът в самата база
}

export interface FoundPage {
  source: SourceKey
  total: number
  counted?: boolean // false = броят не е верен (OpenAlex брои "c++" като "c")
  page: number
  pageSize: number
  results: FoundWork[]
  // Броячи за филтрите (само OpenAlex, само на първа страница).
  facets?: Facets
}

export interface Facets {
  type?: { key: string; count: number }[]
  field?: { key: string; count: number }[]
}
